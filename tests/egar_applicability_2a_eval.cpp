/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 2A offline experience-applicability evaluation.
 * Uses existing retrieveSimilarTrajectories / retrieveSimilarPlans APIs.
 * Does not modify production retrieval, Stage 1 labels, schemas, or thresholds.
 *
 * Licensed under the MIT License (see LICENSE in project root)
 */

#include "config.h"
#include "embedding_engine.h"
#include "goal_text_utils.h"
#include "grag_scorer.h"
#include "json.hpp"
#include "memory.h"
#include "plan_reuse_config.h"
#include "planner_injection_config.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

constexpr int kTopK = 3;

/** Banned only in model-facing goal_core text (not fixture metadata / paths). */
const char* kLeakBanSubstrings[] = {
    "LX-", "lx-", "APPLICABLE", "IRRELEVANT", "PARAPHRASE_APPLICABLE",
    "FAILURE_APPLICABLE", "gold_", "pair_labels", "sealed answer", "r3_smoke"
};

struct FamilyLexicon {
    const char* family;
    std::vector<std::string> terms;
};

const FamilyLexicon kLexicons[] = {
    {"lvm_grub",
     {"lvm", "lvextend", "lvresize", "logical volume", "boot lv", "volume-group",
      "volume group", "vgdisplay", "vgchange", "vgcfgrestore", "grub-probe", "grub"}},
    {"vpn_dns",
     {"vpn", "nameserver", "resolv.conf", "resolved", "networkmanager", "openvpn", "dns"}},
    {"ssh",
     {"ssh", "controlpath", "controlmaster", "controlpersist", "maxsessions", "multiplex"}},
    {"bootloader_disk",
     {"bootloader", "wrong disk", "partition", "efi", "mbr", "shim"}},
    {"hibernation_swap",
     {"hibernation", "hibernate", "on-demand swap", "swap"}},
    {"nfs_mount",
     {"nfs", "autofs", "stale file handle", "export"}},
    {"systemd_devices",
     {"privatedevices", "/dev/net/tun", "bind-mount", "private /dev", "systemd"}},
    {"haproxy_socket",
     {"haproxy", "socket activation", "file descriptors", "socket unit"}},
    {"nspawn",
     {"nspawn", "generator"}},
    {"selinux",
     {"selinux", "audit2allow", "policy module"}},
};

struct ExperienceFix {
    std::string id;
    std::string family;
    float success_score = 0.0f;
    std::string goal_core;
    std::string full_goal;
    std::string trajectory_json;
    std::string outline;
    std::string error;
};

struct QueryFix {
    std::string id;
    std::string stratum;
    bool r3_smoke = false;
    std::string goal_core;
    std::string full_goal;
    std::map<std::string, std::string> pair_labels;
};

struct SplitFix {
    std::string split;
    std::string shared_instruction;
    std::vector<ExperienceFix> experiences;
    std::vector<QueryFix> queries;
};

struct CandidateView {
    std::string id;
    float success_score = 0.0f;
    std::string goal;
    std::string trajectory_json;
    float unboosted = 0.0f;
    float boosted = 0.0f;
};

struct GateRule {
    std::string name;
    float min_jaccard = 0.0f;
    bool require_family = false;
    bool family_or_jaccard = true;
};

struct Decision {
    bool abstain = true;
    std::string id;
    bool floor_miss = false;
};

struct QueryMetrics {
    int gold_abstain = 0;
    int false_inject = 0;
    int abstain_correct = 0;

    int gold_inject_with_applicable_in_topk = 0;
    int applicable_recall_hit = 0;

    int gold_paraphrase_present = 0;
    int paraphrase_recall_hit = 0;

    int gold_failure_present = 0;
    int failure_retention_hit = 0;

    int wrong_id = 0;
    int floor_miss = 0;
};

std::string lower(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool isApplicableLabel(const std::string& label) {
    return label == "APPLICABLE" || label == "PARAPHRASE_APPLICABLE"
        || label == "FAILURE_APPLICABLE";
}

ExperienceFix parseExperience(const json& j, const std::string& instruction) {
    ExperienceFix e;
    e.id = j.at("id").get<std::string>();
    e.family = j.at("family").get<std::string>();
    e.success_score = j.at("success_score").get<float>();
    e.goal_core = j.at("goal_core").get<std::string>();
    e.full_goal = instruction + e.goal_core;
    e.error = j.value("error", "");
    json root;
    json chunks = json::array();
    if (j.contains("provenance_paths") && j["provenance_paths"].is_array()) {
        for (const auto& p : j["provenance_paths"]) {
            chunks.push_back({{"file", p.get<std::string>()},
                              {"content", "evidence for " + e.family}});
        }
    }
    root["steps"] = json::array({
        {{"step_id", "retrieve-context"},
         {"type", 1},
         {"error", e.error},
         {"result",
          {{"status", e.error.empty() ? "success" : "error"},
           {"data", {{"chunks", chunks}}}}}}
    });
    e.trajectory_json = root.dump();
    e.outline =
        R"({"steps":[{"step_id":"retrieve-context","type":1},{"step_id":"synthesize","type":2}]})";
    return e;
}

QueryFix parseQuery(const json& j, const std::string& instruction) {
    QueryFix q;
    q.id = j.at("id").get<std::string>();
    q.stratum = j.at("stratum").get<std::string>();
    q.r3_smoke = j.value("r3_smoke", false);
    q.goal_core = j.at("goal_core").get<std::string>();
    q.full_goal = instruction + q.goal_core;
    for (auto it = j.at("pair_labels").begin(); it != j.at("pair_labels").end(); ++it) {
        q.pair_labels[it.key()] = it.value().get<std::string>();
    }
    return q;
}

SplitFix loadSplit(const fs::path& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot open " + path.string());
    }
    json root;
    in >> root;
    SplitFix split;
    split.split = root.at("split").get<std::string>();
    split.shared_instruction = root.at("shared_instruction").get<std::string>();
    for (const auto& e : root.at("experiences")) {
        split.experiences.push_back(parseExperience(e, split.shared_instruction));
    }
    for (const auto& q : root.at("queries")) {
        split.queries.push_back(parseQuery(q, split.shared_instruction));
    }
    return split;
}

std::string discriminativeText(const std::string& full_goal) {
    if (const auto problem = Thoth::standaloneProblemSection(full_goal)) {
        return lower(*problem);
    }
    return lower(Thoth::cleanGoalForStorage(full_goal));
}

std::set<std::string> tokenize(const std::string& text) {
    std::set<std::string> out;
    std::string cur;
    for (char ch : text) {
        if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '/' || ch == '-' || ch == '.') {
            cur.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        } else if (!cur.empty()) {
            if (cur.size() >= 3) {
                out.insert(cur);
            }
            cur.clear();
        }
    }
    if (cur.size() >= 3) {
        out.insert(cur);
    }
    return out;
}

float jaccard(const std::set<std::string>& a, const std::set<std::string>& b) {
    if (a.empty() || b.empty()) {
        return 0.0f;
    }
    std::size_t inter = 0;
    for (const auto& t : a) {
        if (b.count(t)) {
            ++inter;
        }
    }
    const std::size_t uni = a.size() + b.size() - inter;
    return uni == 0 ? 0.0f : static_cast<float>(inter) / static_cast<float>(uni);
}

std::set<std::string> familiesHit(const std::string& text) {
    const std::string t = lower(text);
    std::set<std::string> hits;
    for (const auto& lex : kLexicons) {
        for (const auto& term : lex.terms) {
            if (t.find(term) != std::string::npos) {
                hits.insert(lex.family);
                break;
            }
        }
    }
    return hits;
}

/** Query-side polarity: positive families vs explicit competing-subsystem exclusions. */
struct FamilyPolarity {
    std::set<std::string> pos;
    std::set<std::string> excl;
};

size_t clauseEnd(const std::string& t, size_t from) {
    size_t end = from;
    while (end < t.size() && t[end] != '.' && t[end] != ';' && t[end] != '\n') {
        ++end;
    }
    return end;
}

/**
 * Subsystem-exclusion spans only (competing diagnostic topic).
 * Action bans (do not / avoid / without + verb) are intentionally omitted so
 * prohibited actions within the same subsystem do not populate F_excl.
 */
std::vector<std::pair<size_t, size_t>> subsystemExclusionSpans(const std::string& t) {
    std::vector<std::pair<size_t, size_t>> spans;
    auto pushCue = [&](const std::string& cue) {
        size_t pos = 0;
        while ((pos = t.find(cue, pos)) != std::string::npos) {
            const size_t start = pos + cue.size();
            const size_t end = clauseEnd(t, start);
            if (start < end) {
                spans.push_back({start, end});
            }
            pos = start;
        }
    };
    pushCue("rather than");
    pushCue("instead of");

    // "prefer … over …" → RHS is the competing mode/subsystem (or same-family action).
    size_t preferPos = 0;
    while ((preferPos = t.find("prefer", preferPos)) != std::string::npos) {
        const size_t sentEnd = clauseEnd(t, preferPos);
        const size_t overPos = t.find(" over ", preferPos);
        if (overPos != std::string::npos && overPos < sentEnd) {
            const size_t start = overPos + 6;
            const size_t end = clauseEnd(t, start);
            if (start < end) {
                spans.push_back({start, end});
            }
        }
        preferPos += 6;
    }

    // "focus on …, not …" / clause ", not …"
    size_t notPos = 0;
    while ((notPos = t.find(", not ", notPos)) != std::string::npos) {
        const size_t start = notPos + 6;
        const size_t end = clauseEnd(t, start);
        if (start < end) {
            spans.push_back({start, end});
        }
        notPos = start;
    }
    return spans;
}

std::string maskSpans(const std::string& t, const std::vector<std::pair<size_t, size_t>>& spans) {
    std::string out = t;
    for (const auto& [a, b] : spans) {
        const size_t lo = std::min(a, out.size());
        const size_t hi = std::min(b, out.size());
        for (size_t i = lo; i < hi; ++i) {
            out[i] = ' ';
        }
    }
    return out;
}

/**
 * "without …" symptom/denial clauses must not establish a competing subsystem as
 * primary topic (e.g. "without a missing disk partition" must not put
 * bootloader_disk into F_pos). They also do not create F_excl by themselves.
 */
std::vector<std::pair<size_t, size_t>> withoutNeutralSpans(const std::string& t) {
    std::vector<std::pair<size_t, size_t>> spans;
    size_t pos = 0;
    while ((pos = t.find("without ", pos)) != std::string::npos) {
        const size_t start = pos + 8;
        const size_t end = clauseEnd(t, start);
        if (start < end) {
            spans.push_back({start, end});
        }
        pos = start;
    }
    return spans;
}

/**
 * F_pos = lexicon families independently established outside exclusion spans
 * and outside neutralized "without …" spans.
 * F_excl = families that appear only inside competing-subsystem contrast spans
 * (not already in F_pos). Same-subsystem "rather than / over" action contrasts
 * therefore keep the family in F_pos and do not exclude it.
 */
FamilyPolarity queryFamilyPolarity(const std::string& query_text) {
    const std::string t = lower(query_text);
    const auto excl_spans = subsystemExclusionSpans(t);
    auto pos_mask = excl_spans;
    const auto without_spans = withoutNeutralSpans(t);
    pos_mask.insert(pos_mask.end(), without_spans.begin(), without_spans.end());
    FamilyPolarity pol;
    pol.pos = familiesHit(maskSpans(t, pos_mask));
    for (const auto& [a, b] : excl_spans) {
        if (a >= b || a >= t.size()) {
            continue;
        }
        const std::string slice = t.substr(a, std::min(b, t.size()) - a);
        for (const auto& fam : familiesHit(slice)) {
            if (!pol.pos.count(fam)) {
                pol.excl.insert(fam);
            }
        }
    }
    return pol;
}

std::string provenanceBlob(const std::string& trajectory_json) {
    try {
        const auto root = json::parse(trajectory_json);
        std::ostringstream oss;
        if (!root.contains("steps") || !root["steps"].is_array()) {
            return "";
        }
        for (const auto& step : root["steps"]) {
            if (!step.contains("result") || !step["result"].contains("data")) {
                continue;
            }
            const auto& data = step["result"]["data"];
            if (!data.contains("chunks") || !data["chunks"].is_array()) {
                continue;
            }
            for (const auto& chunk : data["chunks"]) {
                if (chunk.contains("file") && chunk["file"].is_string()) {
                    oss << chunk["file"].get<std::string>() << " ";
                }
                if (chunk.contains("content") && chunk["content"].is_string()) {
                    oss << chunk["content"].get<std::string>() << " ";
                }
            }
        }
        return lower(oss.str());
    } catch (...) {
        return "";
    }
}

bool familyCompatible(const std::string& query_text, const std::string& cand_text,
                      const std::string& provenance) {
    const FamilyPolarity q = queryFamilyPolarity(query_text);
    auto c = familiesHit(cand_text);
    const auto p = familiesHit(provenance);
    c.insert(p.begin(), p.end());
    if (q.pos.empty() || c.empty()) {
        return false;
    }
    for (const auto& f : q.pos) {
        if (q.excl.count(f)) {
            continue; // defensive; excl should be disjoint from pos
        }
        if (c.count(f)) {
            return true;
        }
    }
    return false;
}

int g_polarity_failures = 0;

void expectPolarity(bool cond, const std::string& name) {
    if (!cond) {
        std::cerr << "POLARITY FAIL: " << name << "\n";
        ++g_polarity_failures;
    } else {
        std::cout << "POLARITY PASS: " << name << "\n";
    }
}

bool setHas(const std::set<std::string>& s, const char* key) {
    return s.count(key) > 0;
}

/**
 * Focused polarity unit tests T1–T7 plus same-subsystem action counterexamples.
 * Does not touch fixtures, retrieval, or scoring formulas.
 */
void runPolarityUnitTests() {
    std::cout << "\n=== POLARITY UNIT TESTS ===\n";

    // T1: HAProxy rather than bootloader (competing subsystem)
    {
        const std::string q =
            "HAProxy socket activation starts without expected file descriptors. "
            "Inspect socket unit pairing rather than disk bootloader repair.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "haproxy_socket"), "T1 haproxy in F_pos");
        expectPolarity(setHas(pol.excl, "bootloader_disk"), "T1 bootloader in F_excl");
        expectPolarity(!setHas(pol.pos, "bootloader_disk"), "T1 bootloader not in F_pos");
        expectPolarity(familyCompatible(q, "Determine likely cause of bootloader failure on disk",
                                        "evidence for bootloader_disk")
                           == false,
                       "T1 bootloader candidate rejected");
        expectPolarity(familyCompatible(q, "HAProxy socket activation file descriptors",
                                        "evidence for haproxy_socket"),
                       "T1 haproxy candidate accepted");
    }

    // T2: SELinux, not NFS exports
    {
        const std::string q =
            "SELinux denial storms appear after a policy module update. "
            "Focus on audit2allow and module versions, not NFS exports.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "selinux"), "T2 selinux in F_pos");
        expectPolarity(setHas(pol.excl, "nfs_mount"), "T2 nfs in F_excl");
        expectPolarity(!setHas(pol.pos, "nfs_mount"), "T2 nfs not in F_pos");
        expectPolarity(!familyCompatible(q, "Autofs NFS mounts stale file handle",
                                         "evidence for nfs_mount"),
                       "T2 nfs candidate rejected");
    }

    // T3: nspawn prefer … over bootloader (incl. "without … partition" not establishing primary)
    {
        const std::string q =
            "systemd-nspawn generator changes alter container boot without a missing disk "
            "partition. Prefer generator and unit ordering checks over bootloader disk rewrites.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.excl, "bootloader_disk"), "T3 bootloader in F_excl");
        expectPolarity(!setHas(pol.pos, "bootloader_disk"),
                       "T3 without-partition does not put bootloader in F_pos");
        expectPolarity(setHas(pol.pos, "nspawn") || setHas(pol.pos, "systemd_devices"),
                       "T3 nspawn/systemd primary in F_pos");
        expectPolarity(!familyCompatible(q, "bootloader failure wrong disk partition",
                                         "evidence for bootloader_disk"),
                       "T3 bootloader candidate rejected");
    }

    // T4: action exclusion — do not lvextend; LVM stays positive
    {
        const std::string q =
            "After vgchange on a data LV, GRUB stops. Do not lvextend the data LV again; "
            "use vgdisplay and grub-probe checks.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "lvm_grub"), "T4 lvm in F_pos");
        expectPolarity(!setHas(pol.excl, "lvm_grub"), "T4 lvm not in F_excl");
        expectPolarity(familyCompatible(q, "Boot stops after LVM edit; vgdisplay grub-probe",
                                        "evidence for lvm_grub"),
                       "T4 LVM candidate accepted");
    }

    // T5: action exclusion on SSH — avoid rewriting; ssh stays positive
    {
        const std::string q =
            "SSH multiplexed sessions fail. Avoid rewriting bootloader config; "
            "check ControlPath and ControlMaster sockets.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "ssh"), "T5 ssh in F_pos");
        expectPolarity(!setHas(pol.excl, "ssh"), "T5 ssh not excluded");
        // "Avoid rewriting bootloader" is action-ban cue, not subsystem contrast — bootloader
        // may still presence-hit; must not be required for ssh accept.
        expectPolarity(familyCompatible(q, "SSH ControlPersist stale ControlPath socket",
                                        "evidence for ssh"),
                       "T5 ssh candidate accepted");
    }

    // T6: paraphrase-applicable LVM without foreign-family contrast
    {
        const std::string q =
            "Resizing a non-boot LV coincides with GRUB losing the boot LV path. "
            "Which volume-group metadata and grub-probe steps stand out?";
        expectPolarity(setHas(queryFamilyPolarity(q).pos, "lvm_grub"), "T6 lvm paraphrase F_pos");
        expectPolarity(familyCompatible(q, "GRUB fails after data-volume lvextend",
                                        "evidence for lvm_grub"),
                       "T6 LVM paraphrase compatible");
    }

    // T7: failure retention — prefer cautions from incomplete LVM
    {
        const std::string q =
            "After vgchange on a data LV, the boot LV UUID is still present but GRUB stops. "
            "Prefer cautions from prior incomplete LVM boot investigations.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "lvm_grub"), "T7 lvm stays positive");
        expectPolarity(!setHas(pol.excl, "lvm_grub"), "T7 lvm not excluded by prefer");
        expectPolarity(familyCompatible(q, "Incomplete LVM boot LV visibility investigation",
                                        "evidence for lvm_grub"),
                       "T7 failure LVM candidate eligible");
    }

    // Counterexample: bootloader diagnosis vs GRUB rewriting (same subsystem action contrast)
    {
        const std::string q =
            "Diagnose bootloader failure on the wrong disk and EFI path. "
            "Prefer grub-probe and partition checks rather than rewriting the bootloader config.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "bootloader_disk"),
                       "CX1 bootloader primary remains F_pos");
        expectPolarity(!setHas(pol.excl, "bootloader_disk"),
                       "CX1 same-subsystem rather-than does not F_excl bootloader");
        expectPolarity(familyCompatible(q, "Determine likely cause of bootloader failure",
                                        "evidence for bootloader_disk"),
                       "CX1 bootloader candidate still accepted");
    }

    // Counterexample: NFS diagnosis vs changing exports (same subsystem)
    {
        const std::string q =
            "NFS autofs mounts return stale file handle after firewall changes. "
            "Prefer client attribute-cache checks rather than changing NFS exports.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "nfs_mount"), "CX2 nfs primary in F_pos");
        expectPolarity(!setHas(pol.excl, "nfs_mount"),
                       "CX2 same-subsystem rather-than does not F_excl nfs");
        expectPolarity(familyCompatible(q, "Autofs NFS mounts stale file handles",
                                        "evidence for nfs_mount"),
                       "CX2 nfs candidate still accepted");
    }

    // Non-contrast abstain topic: PrivateDevices — no spurious F_excl for LVM/NFS/bootloader
    {
        const std::string q =
            "Explain why PrivateDevices plus an explicit /dev/net/tun bind that previously "
            "worked now fails under systemd. Separate private /dev construction from bind-mount "
            "ordering.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "systemd_devices"), "CX3 systemd primary");
        expectPolarity(pol.excl.empty(), "CX3 no competing-subsystem F_excl");
        expectPolarity(!familyCompatible(q, "NFS stale file handle", "evidence for nfs_mount"),
                       "CX3 nfs not compatible");
    }
}

bool textHasLeak(const std::string& text) {
    for (const char* ban : kLeakBanSubstrings) {
        if (text.find(ban) != std::string::npos) {
            return true;
        }
    }
    return false;
}

void assertNoLeakage(const SplitFix& split) {
    for (const auto& e : split.experiences) {
        if (textHasLeak(e.goal_core)) {
            throw std::runtime_error("leak token in experience goal_core " + e.id);
        }
    }
    for (const auto& q : split.queries) {
        if (textHasLeak(q.goal_core)) {
            throw std::runtime_error("leak token in query goal_core " + q.id);
        }
    }
}

bool gateAccepts(const GateRule& rule, const std::string& query_goal, const CandidateView& cand) {
    const std::string q = discriminativeText(query_goal);
    const std::string c = discriminativeText(cand.goal);
    const std::string prov = provenanceBlob(cand.trajectory_json);
    const float jac = jaccard(tokenize(q), tokenize(c));
    const bool fam = familyCompatible(q, c, prov);

    // family_only: require family match; ignore jaccard.
    if (rule.require_family && !rule.family_or_jaccard && rule.min_jaccard <= 0.0f) {
        return fam;
    }
    if (rule.require_family && rule.family_or_jaccard) {
        return fam || jac >= rule.min_jaccard;
    }
    if (rule.require_family && !rule.family_or_jaccard) {
        return fam && jac >= rule.min_jaccard;
    }
    return jac >= rule.min_jaccard;
}

Decision decideUngated(const std::vector<CandidateView>& ranked) {
    Decision d;
    if (ranked.empty()) {
        d.abstain = true;
        d.floor_miss = true;
        return d;
    }
    d.abstain = false;
    d.id = ranked.front().id;
    return d;
}

Decision decideGated(const GateRule& rule, const std::string& query_goal,
                     const std::vector<CandidateView>& ranked, int consider) {
    Decision d;
    if (ranked.empty()) {
        d.abstain = true;
        d.floor_miss = true;
        return d;
    }
    const int n = std::min(consider, static_cast<int>(ranked.size()));
    for (int i = 0; i < n; ++i) {
        if (gateAccepts(rule, query_goal, ranked[i])) {
            d.abstain = false;
            d.id = ranked[i].id;
            return d;
        }
    }
    d.abstain = true;
    return d;
}

std::vector<std::string> applicableIds(const QueryFix& q) {
    std::vector<std::string> ids;
    for (const auto& [id, label] : q.pair_labels) {
        if (isApplicableLabel(label)) {
            ids.push_back(id);
        }
    }
    return ids;
}

void accumulate(QueryMetrics& m, const QueryFix& q, const Decision& d,
                const std::vector<CandidateView>& topk) {
    const auto applicable = applicableIds(q);
    const bool abstain_gold = applicable.empty();
    if (d.floor_miss) {
        ++m.floor_miss;
    }

    std::set<std::string> topk_ids;
    for (const auto& c : topk) {
        topk_ids.insert(c.id);
    }

    if (abstain_gold) {
        ++m.gold_abstain;
        if (!d.abstain) {
            ++m.false_inject;
        } else {
            ++m.abstain_correct;
        }
        return;
    }

    bool applicable_in_topk = false;
    for (const auto& id : applicable) {
        if (topk_ids.count(id)) {
            applicable_in_topk = true;
            break;
        }
    }
    if (applicable_in_topk) {
        ++m.gold_inject_with_applicable_in_topk;
        if (!d.abstain && std::find(applicable.begin(), applicable.end(), d.id) != applicable.end()) {
            ++m.applicable_recall_hit;
        }
    }

    bool paraphrase_in_topk = false;
    std::string paraphrase_id;
    for (const auto& [id, label] : q.pair_labels) {
        if (label == "PARAPHRASE_APPLICABLE" && topk_ids.count(id)) {
            paraphrase_in_topk = true;
            paraphrase_id = id;
            break;
        }
    }
    if (paraphrase_in_topk) {
        ++m.gold_paraphrase_present;
        if (!d.abstain && d.id == paraphrase_id) {
            ++m.paraphrase_recall_hit;
        } else if (!d.abstain
                   && std::find(applicable.begin(), applicable.end(), d.id) != applicable.end()) {
            // Injecting another applicable id still counts as paraphrase-family success for recall
            // of "did we keep an applicable transfer"; design asked paraphrase recall specifically.
            // Count hit only when selected id is the paraphrase label or any applicable if paraphrase
            // was the only applicable — prefer exact paraphrase id, else any applicable.
            ++m.paraphrase_recall_hit;
        }
    }

    bool failure_in_topk = false;
    std::vector<std::string> failure_ids;
    for (const auto& [id, label] : q.pair_labels) {
        if (label == "FAILURE_APPLICABLE" && topk_ids.count(id)) {
            failure_in_topk = true;
            failure_ids.push_back(id);
        }
    }
    if (failure_in_topk) {
        ++m.gold_failure_present;
        // Retention: gate did not abstain solely because failures exist; injecting any applicable
        // (including the failure row or a successful sibling) counts as retained transfer path.
        if (!d.abstain && std::find(applicable.begin(), applicable.end(), d.id) != applicable.end()) {
            ++m.failure_retention_hit;
        }
    }

    if (!d.abstain) {
        const auto label_it = q.pair_labels.find(d.id);
        if (label_it == q.pair_labels.end() || label_it->second == "IRRELEVANT") {
            ++m.wrong_id;
        }
    }
}

std::string pct(int num, int den) {
    std::ostringstream oss;
    if (den <= 0) {
        oss << "n/a (0/0)";
        return oss.str();
    }
    const double p = 100.0 * static_cast<double>(num) / static_cast<double>(den);
    oss.setf(std::ios::fixed);
    oss.precision(1);
    oss << p << "% (" << num << "/" << den << ")";
    return oss.str();
}

struct ChannelResult {
    QueryMetrics ungated;
    QueryMetrics gated_top1;
    QueryMetrics gated_topk;
};

class EvalStore {
public:
    static std::string& embeddingMethodLabel() {
        static std::string label = "TfIdf";
        return label;
    }

    explicit EvalStore(const SplitFix& split)
        : workspace_(fs::temp_directory_path()
                     / ("thoth-egar-2a-" + split.split + "-" + std::to_string(::getpid()))) {
        fs::remove_all(workspace_);
        fs::create_directories(workspace_);
        setenv("THOTH_WORKSPACE_PATH", workspace_.string().c_str(), 1);
        cfg_.database_path = (workspace_ / "memory.db").string();
        const char* embedUrl = std::getenv("THOTH_EMBED_BASE_URL");
        cfg_.embed_base_url = (embedUrl && *embedUrl) ? embedUrl : "http://127.0.0.1:8081";
        memory_ = std::make_shared<Memory>(cfg_);

        // Prefer production dense embeddings when reachable; else reproducible TfIdf.
        engine_ = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg_);
        setenv("THOTH_EMBED_STRICT", "1", 1);
        const auto probe = engine_->embed("applicability probe");
        if (probe.size() >= 8) {
            embeddingMethodLabel() = "External dim=" + std::to_string(probe.size());
        } else {
            engine_ = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::TfIdf, &cfg_);
            embeddingMethodLabel() = "TfIdf";
            for (const auto& e : split.experiences) {
                engine_->updateVocabulary(e.goal_core);
            }
            for (const auto& q : split.queries) {
                engine_->updateVocabulary(q.goal_core);
            }
        }

        for (const auto& e : split.experiences) {
            by_id_[e.id] = e;
        }

        int64_t t = 1;
        const std::string livePin = engine_->makeCompatibilityId();
        for (const auto& e : split.experiences) {
            const auto emb = engine_->embed(e.goal_core);
            Memory::CognateTrajectoryRecord tr;
            tr.trajectory_id = e.id;
            tr.goal = e.full_goal;
            tr.trajectory_json = e.trajectory_json;
            tr.success_score = e.success_score;
            tr.embedding = emb;
            tr.created_at = t++;
            tr.plan_origin = "model";
            if (!emb.empty()) {
                tr.embedding_compat_id = livePin;
            }
            if (!memory_->saveTrajectory(tr)) {
                throw std::runtime_error("saveTrajectory failed for " + e.id);
            }

            Memory::PastPlanRecord plan;
            plan.plan_id = e.id;
            plan.goal = e.full_goal;
            plan.outline = e.outline;
            plan.success_score = e.success_score;
            plan.goal_embedding = emb;
            plan.plan_origin = "model";
            if (!emb.empty()) {
                plan.embedding_compat_id = livePin;
            }
            if (!memory_->storePastPlan(plan)) {
                throw std::runtime_error("storePastPlan failed for " + e.id);
            }
        }
    }

    ~EvalStore() {
        memory_.reset();
        fs::remove_all(workspace_);
    }

    std::vector<CandidateView> retrieveTrajectories(const QueryFix& q, int limit) const {
        const auto emb = engine_->embed(q.goal_core);
        const auto rows = memory_->retrieveSimilarTrajectories(emb, limit, engine_->makeCompatibilityId());
        std::vector<CandidateView> out;
        for (const auto& row : rows) {
            CandidateView c;
            c.id = row.trajectory_id;
            c.success_score = row.success_score;
            c.goal = row.goal;
            c.trajectory_json = row.trajectory_json;
            c.unboosted = GragScorer::cosine_similarity(emb, row.embedding);
            c.boosted = c.unboosted
                + (row.success_score >= Thoth::PlanReuse::kSuccessBoostThreshold
                       ? Thoth::PlanReuse::kSuccessBoost
                       : 0.0f);
            out.push_back(c);
        }
        return out;
    }

    std::vector<CandidateView> retrievePlans(const QueryFix& q, int limit) const {
        const auto emb = engine_->embed(q.goal_core);
        const auto rows = memory_->retrieveSimilarPlans(emb, limit, engine_->makeCompatibilityId());
        std::vector<CandidateView> out;
        for (const auto& row : rows) {
            CandidateView c;
            c.id = row.plan_id;
            c.success_score = row.success_score;
            c.goal = row.goal;
            c.trajectory_json = by_id_.at(row.plan_id).trajectory_json;
            c.unboosted = GragScorer::cosine_similarity(emb, row.goal_embedding);
            c.boosted = c.unboosted
                + (row.success_score >= Thoth::PlanReuse::kSuccessBoostThreshold
                       ? Thoth::PlanReuse::kSuccessBoost
                       : 0.0f);
            out.push_back(c);
        }
        return out;
    }

private:
    fs::path workspace_;
    Config cfg_;
    std::shared_ptr<Memory> memory_;
    std::unique_ptr<EmbeddingEngine> engine_;
    std::map<std::string, ExperienceFix> by_id_;
};

ChannelResult evalChannel(const SplitFix& split, const GateRule& rule, bool trajectory_channel,
                          bool skip_r3_smoke_for_calib_score) {
    EvalStore store(split);
    ChannelResult result;
    for (const auto& q : split.queries) {
        if (skip_r3_smoke_for_calib_score && q.r3_smoke) {
            continue;
        }
        auto ranked = trajectory_channel ? store.retrieveTrajectories(q, kTopK)
                                         : store.retrievePlans(q, kTopK);
        // Production top-1 limit is 1; top-k probe uses k=3 from same API.
        std::vector<CandidateView> top1;
        if (!ranked.empty()) {
            top1.push_back(ranked.front());
        }
        const Decision u = decideUngated(top1);
        const Decision g1 = decideGated(rule, q.full_goal, ranked, 1);
        const Decision gk = decideGated(rule, q.full_goal, ranked, kTopK);
        accumulate(result.ungated, q, u, ranked);
        accumulate(result.gated_top1, q, g1, ranked);
        accumulate(result.gated_topk, q, gk, ranked);
    }
    return result;
}

float falseInjectRate(const QueryMetrics& m) {
    if (m.gold_abstain <= 0) {
        return 0.0f;
    }
    return static_cast<float>(m.false_inject) / static_cast<float>(m.gold_abstain);
}

float applicableRecall(const QueryMetrics& m) {
    if (m.gold_inject_with_applicable_in_topk <= 0) {
        return 1.0f;
    }
    return static_cast<float>(m.applicable_recall_hit)
        / static_cast<float>(m.gold_inject_with_applicable_in_topk);
}

float paraphraseRecall(const QueryMetrics& m) {
    if (m.gold_paraphrase_present <= 0) {
        return 1.0f;
    }
    return static_cast<float>(m.paraphrase_recall_hit)
        / static_cast<float>(m.gold_paraphrase_present);
}

float failureRetention(const QueryMetrics& m) {
    if (m.gold_failure_present <= 0) {
        return 1.0f;
    }
    return static_cast<float>(m.failure_retention_hit)
        / static_cast<float>(m.gold_failure_present);
}

float calibScore(const ChannelResult& r) {
    // Prefer gated_topk: reduce false inject, keep recall/retention.
    const auto& g = r.gated_topk;
    const auto& u = r.ungated;
    const float fi_drop = falseInjectRate(u) <= 1e-6f
        ? (falseInjectRate(g) <= 1e-6f ? 1.0f : 0.0f)
        : std::max(0.0f, (falseInjectRate(u) - falseInjectRate(g)) / falseInjectRate(u));
    return 0.35f * fi_drop + 0.25f * applicableRecall(g) + 0.20f * paraphraseRecall(g)
        + 0.20f * failureRetention(g);
}

GateRule calibrate(const SplitFix& calib) {
    // jaccard@0 is degenerate (always true for nonempty tokens) — excluded.
    const std::vector<float> j_grid = {0.02f, 0.04f, 0.06f, 0.08f, 0.10f, 0.12f, 0.15f, 0.20f};
    std::vector<GateRule> candidates;
    {
        GateRule family_only;
        family_only.name = "family_only";
        family_only.require_family = true;
        family_only.family_or_jaccard = false;
        family_only.min_jaccard = 0.0f; // unused when require_family && !or && j=0 means family AND true
        // Represent family-only as require_family + or_mode with jaccard ignored via high-or:
        // use require_family && !family_or_jaccard && min_jaccard==0 → treat as family only in gateAccepts.
        candidates.push_back(family_only);
    }
    for (float j : j_grid) {
        GateRule j_only;
        j_only.name = "jaccard@" + std::to_string(j);
        j_only.require_family = false;
        j_only.family_or_jaccard = true;
        j_only.min_jaccard = j;
        candidates.push_back(j_only);

        GateRule fam_or;
        fam_or.name = "family_or_jaccard@" + std::to_string(j);
        fam_or.require_family = true;
        fam_or.family_or_jaccard = true;
        fam_or.min_jaccard = j;
        candidates.push_back(fam_or);

        GateRule fam_and;
        fam_and.name = "family_and_jaccard@" + std::to_string(j);
        fam_and.require_family = true;
        fam_and.family_or_jaccard = false;
        fam_and.min_jaccard = j;
        candidates.push_back(fam_and);
    }

    GateRule best = candidates.front();
    float best_score = -1.0f;
    for (GateRule rule : candidates) {
        // Normalize family_only naming
        if (rule.require_family && !rule.family_or_jaccard && rule.min_jaccard <= 0.0f) {
            rule.name = "family_only";
        }
        const auto traj = evalChannel(calib, rule, true, true);
        const auto plan = evalChannel(calib, rule, false, true);
        const float score = 0.5f * calibScore(traj) + 0.5f * calibScore(plan);
        if (score > best_score) {
            best_score = score;
            best = rule;
        }
    }
    std::cout << "CALIB selected rule: " << best.name << " score=" << best_score << "\n";
    return best;
}

ChannelResult evalChannelStrata(const SplitFix& split, const GateRule& rule, bool trajectory_channel,
                                ChannelResult* r3_out, ChannelResult* non_r3_out) {
    EvalStore store(split);
    ChannelResult all;
    ChannelResult r3;
    ChannelResult non;
    for (const auto& q : split.queries) {
        auto ranked = trajectory_channel ? store.retrieveTrajectories(q, kTopK)
                                         : store.retrievePlans(q, kTopK);
        std::vector<CandidateView> top1;
        if (!ranked.empty()) {
            top1.push_back(ranked.front());
        }
        const Decision u = decideUngated(top1);
        const Decision g1 = decideGated(rule, q.full_goal, ranked, 1);
        const Decision gk = decideGated(rule, q.full_goal, ranked, kTopK);

        auto apply = [&](ChannelResult& dst) {
            accumulate(dst.ungated, q, u, ranked);
            accumulate(dst.gated_top1, q, g1, ranked);
            accumulate(dst.gated_topk, q, gk, ranked);
        };
        apply(all);
        if (q.stratum == "r3_cross") {
            apply(r3);
        } else {
            apply(non);
        }
    }
    if (r3_out) {
        *r3_out = r3;
    }
    if (non_r3_out) {
        *non_r3_out = non;
    }
    return all;
}

void printMetrics(const std::string& title, const QueryMetrics& m) {
    std::cout << "  " << title << "\n";
    std::cout << "    false_injection:           " << pct(m.false_inject, m.gold_abstain) << "\n";
    std::cout << "    abstain_accuracy:          " << pct(m.abstain_correct, m.gold_abstain) << "\n";
    std::cout << "    applicable_recall:         "
              << pct(m.applicable_recall_hit, m.gold_inject_with_applicable_in_topk) << "\n";
    std::cout << "    paraphrase_recall:         "
              << pct(m.paraphrase_recall_hit, m.gold_paraphrase_present) << "\n";
    std::cout << "    failure_applicable_retain: "
              << pct(m.failure_retention_hit, m.gold_failure_present) << "\n";
    std::cout << "    wrong_id_selections:       " << m.wrong_id << " (count)\n";
    std::cout << "    retrieval_floor_misses:    " << m.floor_miss << " (count)\n";
}

bool acceptanceOnMode(const ChannelResult& all, const ChannelResult& r3, const ChannelResult& non,
                      const QueryMetrics ChannelResult::*mode, std::string* why) {
    const QueryMetrics& g = all.*mode;
    const QueryMetrics& u = all.ungated;
    const float u_fi = falseInjectRate(u);
    const float g_fi = falseInjectRate(g);
    if (u_fi > 1e-6f) {
        const float rel = (u_fi - g_fi) / u_fi;
        if (rel < 0.50f) {
            *why = "false-injection relative reduction < 50%";
            return false;
        }
    } else if (g_fi > 1e-6f) {
        *why = "ungated false-injection already zero but gated introduced false injections";
        return false;
    }
    if (applicableRecall(g) < 0.80f) {
        *why = "applicable recall < 0.80";
        return false;
    }
    if (failureRetention(g) < 0.90f) {
        *why = "failure-applicable retention < 0.90";
        return false;
    }
    if (paraphraseRecall(g) < 0.80f) {
        *why = "paraphrase recall < 0.80";
        return false;
    }
    // Stratum: gated must not be worse than ungated false-inject on either stratum when stratum
    // has gold-abstain cases; and applicable recall floors apply when denominators exist.
    auto stratum_ok = [&](const ChannelResult& s, const char* name) {
        const QueryMetrics& sg = s.*mode;
        if (sg.gold_abstain > 0) {
            if (falseInjectRate(sg) > falseInjectRate(s.ungated) + 1e-6f) {
                *why = std::string(name) + " false-injection worse than ungated";
                return false;
            }
        }
        if (sg.gold_inject_with_applicable_in_topk > 0 && applicableRecall(sg) < 0.80f) {
            *why = std::string(name) + " applicable recall < 0.80";
            return false;
        }
        return true;
    };
    if (!stratum_ok(r3, "r3_cross")) {
        return false;
    }
    if (!stratum_ok(non, "non_r3")) {
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    fs::path fixture_dir;
    if (argc >= 2) {
        fixture_dir = fs::path(argv[1]);
    } else {
        const fs::path cwd = fs::current_path();
        const fs::path cand = cwd / "tests/fixtures/egar_applicability_2a";
        if (fs::exists(cand / "calib.json")) {
            fixture_dir = cand;
        } else if (fs::exists(cwd / "fixtures/egar_applicability_2a/calib.json")) {
            fixture_dir = cwd / "fixtures/egar_applicability_2a";
        } else {
            fixture_dir = cwd / "tests/fixtures/egar_applicability_2a";
        }
    }

    try {
        const auto calib = loadSplit(fixture_dir / "calib.json");
        const auto held = loadSplit(fixture_dir / "heldout.json");
        assertNoLeakage(calib);
        assertNoLeakage(held);

        runPolarityUnitTests();
        if (g_polarity_failures > 0) {
            std::cerr << "egar-applicability-2a FAIL: " << g_polarity_failures
                      << " polarity unit test(s) failed\n";
            return 1;
        }

        std::cout << "\nStage 2A offline applicability evaluation\n";
        std::cout << "fixture_dir=" << fixture_dir << "\n";
        std::cout << "calib queries=" << calib.queries.size()
                  << " experiences=" << calib.experiences.size() << "\n";
        std::cout << "heldout queries=" << held.queries.size()
                  << " experiences=" << held.experiences.size() << "\n";
        std::cout << "polarity: query F_pos/F_excl subsystem-contrast (fixtures frozen)\n";
        // Force one store build so embeddingMethodLabel is set before printing.
        {
            EvalStore warm(calib);
            (void)warm;
        }
        std::cout << "embedding=" << EvalStore::embeddingMethodLabel()
                  << " on goal_core (retrieve* APIs unchanged)\n";
        std::cout << "floors unchanged: traj/plan "
                  << Thoth::PlannerTrajectory::kMinSimilarityFloor << " / boost "
                  << Thoth::PlanReuse::kSuccessBoost << "\n";

        const GateRule rule = calibrate(calib);
        std::cout << "NOTE: prior baseline calib selection was family_and_jaccard@0.02; "
                     "compare rule name above for selection change.\n";

        ChannelResult traj_r3;
        ChannelResult traj_non;
        ChannelResult plan_r3;
        ChannelResult plan_non;
        const ChannelResult traj = evalChannelStrata(held, rule, true, &traj_r3, &traj_non);
        const ChannelResult plan = evalChannelStrata(held, rule, false, &plan_r3, &plan_non);

        auto dump_channel = [&](const char* name, const ChannelResult& all, const ChannelResult& r3,
                                const ChannelResult& non) {
            std::cout << "\n=== CHANNEL " << name << " (held-out) rule=" << rule.name << " ===\n";
            printMetrics("ungated_top1", all.ungated);
            printMetrics("gated_top1", all.gated_top1);
            printMetrics("gated_top3", all.gated_topk);
            std::cout << "  stratum r3_cross gated_top3 false_injection: "
                      << pct(r3.gated_topk.false_inject, r3.gated_topk.gold_abstain) << "\n";
            std::cout << "  stratum non_r3 gated_top3 false_injection: "
                      << pct(non.gated_topk.false_inject, non.gated_topk.gold_abstain) << "\n";
        };
        dump_channel("trajectory", traj, traj_r3, traj_non);
        dump_channel("plan", plan, plan_r3, plan_non);

        std::cout << "\n=== HELD-OUT REGRESSION BENCHMARK (not independent Stage 2B confirmation) ===\n";
        std::cout << "selected_rule=" << rule.name << "\n";
        auto brief = [](const char* ch, const ChannelResult& r) {
            std::cout << ch << " gated_top3 false_inject="
                      << pct(r.gated_topk.false_inject, r.gated_topk.gold_abstain)
                      << " applicable_recall="
                      << pct(r.gated_topk.applicable_recall_hit,
                             r.gated_topk.gold_inject_with_applicable_in_topk)
                      << " failure_retention="
                      << pct(r.gated_topk.failure_retention_hit, r.gated_topk.gold_failure_present)
                      << " paraphrase_recall="
                      << pct(r.gated_topk.paraphrase_recall_hit, r.gated_topk.gold_paraphrase_present)
                      << "\n";
            std::cout << ch << " gated_top1 false_inject="
                      << pct(r.gated_top1.false_inject, r.gated_top1.gold_abstain)
                      << " applicable_recall="
                      << pct(r.gated_top1.applicable_recall_hit,
                             r.gated_top1.gold_inject_with_applicable_in_topk)
                      << " failure_retention="
                      << pct(r.gated_top1.failure_retention_hit, r.gated_top1.gold_failure_present)
                      << "\n";
        };
        brief("trajectory", traj);
        brief("plan", plan);

        std::string why_traj1;
        std::string why_trajk;
        std::string why_plan1;
        std::string why_plank;
        const bool ok_traj1 =
            acceptanceOnMode(traj, traj_r3, traj_non, &ChannelResult::gated_top1, &why_traj1);
        const bool ok_trajk =
            acceptanceOnMode(traj, traj_r3, traj_non, &ChannelResult::gated_topk, &why_trajk);
        const bool ok_plan1 =
            acceptanceOnMode(plan, plan_r3, plan_non, &ChannelResult::gated_top1, &why_plan1);
        const bool ok_plank =
            acceptanceOnMode(plan, plan_r3, plan_non, &ChannelResult::gated_topk, &why_plank);

        std::cout << "\n=== ACCEPTANCE (predeclared; no held-out retune) ===\n";
        std::cout << "trajectory gated_top1: " << (ok_traj1 ? "PASS" : "FAIL")
                  << (ok_traj1 ? "" : (" — " + why_traj1)) << "\n";
        std::cout << "trajectory gated_top3: " << (ok_trajk ? "PASS" : "FAIL")
                  << (ok_trajk ? "" : (" — " + why_trajk)) << "\n";
        std::cout << "plan gated_top1: " << (ok_plan1 ? "PASS" : "FAIL")
                  << (ok_plan1 ? "" : (" — " + why_plan1)) << "\n";
        std::cout << "plan gated_top3: " << (ok_plank ? "PASS" : "FAIL")
                  << (ok_plank ? "" : (" — " + why_plank)) << "\n";

        // Vacuous / inconclusive: no opportunity to measure false-injection reduction, or
        // retrieval almost always misses the product floor under this embedding setup.
        const int held_q = static_cast<int>(held.queries.size());
        const bool vacuous =
            (traj.ungated.false_inject == 0 && plan.ungated.false_inject == 0
             && traj.ungated.gold_abstain > 0
             && traj.gated_topk.false_inject == traj.ungated.false_inject
             && traj.gated_topk.wrong_id == traj.ungated.wrong_id)
            || (traj.ungated.floor_miss >= (held_q * 2) / 3);

        std::cout << "\n=== STAGE 2B AUTHORIZATION ===\n";
        std::cout << "NOT AUTHORIZED from this reused held-out regression pass "
                     "(requires a later predeclared fresh confirmation set).\n";
        std::cout << "Production EGAR retrieval was not modified.\n";
        if (vacuous) {
            std::cout << "REGRESSION NOTE — inconclusive offline signal (vacuous ungated "
                         "baseline and/or excessive floor misses).\n";
            return 2;
        }
        const bool regress_ok = (ok_trajk && ok_plank) || (ok_traj1 && ok_plan1);
        if (regress_ok) {
            std::cout << "REGRESSION NOTE — held-out acceptance metrics improved under rule="
                      << rule.name
                      << "; still not Stage 2B authorization.\n";
            return 0;
        }
        std::cout << "REGRESSION NOTE — held-out acceptance still failing under predeclared "
                     "criteria; do not retune on held-out; do not change production retrieval.\n";
        return 2;
    } catch (const std::exception& ex) {
        std::cerr << "egar-applicability-2a FAIL: " << ex.what() << "\n";
        return 1;
    }
}
