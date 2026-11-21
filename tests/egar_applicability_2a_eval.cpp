/*
 * Copyright (c) 2026 Steve Meierotto
 *
 * Thoth — Stage 2A offline experience-applicability evaluation.
 * Uses existing retrieveSimilarTrajectories / retrieveSimilarPlans APIs.
 * Does not modify production retrieval, Stage 1 labels, schemas, or thresholds.
 *
 * Confirmation mode (Stage-2A-IC): --confirm --require-external-768
 * locks family_and_jaccard@0.02 (no recalibration) on confirm.json.
 *
 * Stage 2A.1a: complete technical-token family matching, tightened
 * systemd_devices evidence (no bare "systemd"), and conservative
 * subsystem-denial polarity. Does not retune Jaccard or retrieval.
 *
 * Confirm fixture is spent after the sealed Stage-2A-IC NO-GO pass.
 * Further --confirm runs keep Stage-2A-IC decision formulas for
 * regression metrics only and must report non-authoritative status.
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
    // Bare "systemd" omitted: unrelated unit names (systemd-timesyncd,
    // systemd-resolved, systemd-nspawn) must not establish this family.
    // "private device" covers PrivateDevices paraphrases without matching
    // unrelated "systemd-*" service names.
    {"systemd_devices",
     {"privatedevices", "private device", "/dev/net/tun", "bind-mount",
      "bind ordering", "private /dev"}},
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

    // Non-gating diagnostic (Stage-2A-IC): FAILURE_APPLICABLE present in retrieved
    // top-k and selected by this mode's decision.
    int failure_specific_present = 0;
    int failure_specific_hit = 0;
};

bool g_require_external_768 = false;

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

/** Alphanumeric / underscore continue a technical identifier token. */
bool isTechTokenChar(unsigned char c) {
    return std::isalnum(c) != 0 || c == '_';
}

/**
 * Complete technical-token match: lexicon term must appear with non-identifier
 * boundaries on both sides (string edges count). Rejects substring collisions
 * such as "efi" inside "cachefile" while still matching "grub" in "grub-probe"
 * and hyphen segments such as "nspawn" in "systemd-nspawn".
 */
bool technicalTermMatch(const std::string& haystack, const std::string& term) {
    if (term.empty() || haystack.empty()) {
        return false;
    }
    size_t pos = 0;
    while ((pos = haystack.find(term, pos)) != std::string::npos) {
        const bool left_ok =
            (pos == 0) || !isTechTokenChar(static_cast<unsigned char>(haystack[pos - 1]));
        const size_t end = pos + term.size();
        const bool right_ok =
            (end >= haystack.size())
            || !isTechTokenChar(static_cast<unsigned char>(haystack[end]));
        if (left_ok && right_ok) {
            return true;
        }
        ++pos;
    }
    return false;
}

std::set<std::string> familiesHit(const std::string& text) {
    const std::string t = lower(text);
    std::set<std::string> hits;
    for (const auto& lex : kLexicons) {
        for (const auto& term : lex.terms) {
            if (technicalTermMatch(t, term)) {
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
 * Malfunction phrasing ("fails", "broken", "denial storms") is not treated as
 * exclusion — see subsystemDenialSpans for explicit absence/disabled denial.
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
    // "do not treat this as <competing topics>" — lure/denial of foreign
    // subsystems (distinct from action bans like "do not lvextend").
    pushCue("do not treat this as");
    pushCue("don't treat this as");
    pushCue("do not treat it as");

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

/**
 * Explicit subsystem denial / absence (not malfunction, not action bans).
 * Families hit inside these spans are masked from F_pos and may enter F_excl.
 * Cues require a lexicon family hit in the span — bare "not" alone is inert.
 */
std::vector<std::pair<size_t, size_t>> subsystemDenialSpans(const std::string& t) {
    std::vector<std::pair<size_t, size_t>> spans;
    auto pushAfterCue = [&](const std::string& cue) {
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
    // Longer cues first so "is not an" / "is not a" win over "is not ".
    pushAfterCue("is not an ");
    pushAfterCue("is not a ");
    pushAfterCue("is not ");
    pushAfterCue("not an ");
    pushAfterCue("not a ");

    auto pushDisabledSubject = [&](const std::string& cue) {
        size_t pos = 0;
        while ((pos = t.find(cue, pos)) != std::string::npos) {
            size_t start = pos;
            while (start > 0 && t[start - 1] != '.' && t[start - 1] != ';'
                   && t[start - 1] != '\n') {
                --start;
            }
            while (start < pos
                   && std::isspace(static_cast<unsigned char>(t[start])) != 0) {
                ++start;
            }
            if (start < pos) {
                spans.push_back({start, pos});
            }
            pos += cue.size();
        }
    };
    pushDisabledSubject(" is disabled");
    pushDisabledSubject(" are disabled");

    // "with <subsystem> disabled" — content between with and disabled.
    size_t withPos = 0;
    while ((withPos = t.find("with ", withPos)) != std::string::npos) {
        const size_t clause_end = clauseEnd(t, withPos);
        const size_t dis = t.find(" disabled", withPos);
        if (dis != std::string::npos && dis < clause_end) {
            const size_t start = withPos + 5;
            if (start < dis) {
                spans.push_back({start, dis});
            }
        }
        withPos += 5;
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
 * F_pos = lexicon families independently established outside exclusion spans,
 * explicit denial spans, and neutralized "without …" spans.
 * F_excl = competing-subsystem contrast families not already in F_pos, plus
 * any family named by an explicit denial span (denial wins over co-present
 * sibling terms such as "autofs" beside "is not an NFS …").
 * Same-subsystem "rather than / over" action contrasts and malfunction
 * phrasing keep the family in F_pos and do not exclude it.
 */
FamilyPolarity queryFamilyPolarity(const std::string& query_text) {
    const std::string t = lower(query_text);
    const auto excl_spans = subsystemExclusionSpans(t);
    const auto denial_spans = subsystemDenialSpans(t);
    auto pos_mask = excl_spans;
    pos_mask.insert(pos_mask.end(), denial_spans.begin(), denial_spans.end());
    const auto without_spans = withoutNeutralSpans(t);
    pos_mask.insert(pos_mask.end(), without_spans.begin(), without_spans.end());
    FamilyPolarity pol;
    pol.pos = familiesHit(maskSpans(t, pos_mask));
    // Contrast exclusions: only families that did not independently establish F_pos.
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
    // Explicit denial: strip from F_pos and force F_excl (stronger than contrast).
    for (const auto& [a, b] : denial_spans) {
        if (a >= b || a >= t.size()) {
            continue;
        }
        const std::string slice = t.substr(a, std::min(b, t.size()) - a);
        for (const auto& fam : familiesHit(slice)) {
            pol.pos.erase(fam);
            pol.excl.insert(fam);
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
 * Focused polarity / lexical unit tests (T1–T7 heritage + 2A.1a hygiene).
 * Does not touch fixtures, retrieval, scoring formulas, or thresholds.
 */
void runPolarityUnitTests() {
    std::cout << "\n=== POLARITY UNIT TESTS (Stage 2A.1a) ===\n";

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

    // --- Stage 2A.1a lexical hygiene ---

    // H1: valid technical identifiers (hyphen compounds, multi-word, paths)
    {
        expectPolarity(setHas(familiesHit("run grub-probe against the boot LV"), "lvm_grub"),
                       "H1 grub-probe → lvm_grub");
        expectPolarity(setHas(familiesHit("inspect volume-group metadata"), "lvm_grub"),
                       "H1 volume-group → lvm_grub");
        expectPolarity(setHas(familiesHit("bind /dev/net/tun into the namespace"), "systemd_devices"),
                       "H1 /dev/net/tun → systemd_devices");
        expectPolarity(setHas(familiesHit("systemd-nspawn generator ordering"), "nspawn"),
                       "H1 systemd-nspawn → nspawn");
        expectPolarity(!setHas(familiesHit("systemd-nspawn generator ordering"), "systemd_devices"),
                       "H1 systemd-nspawn does not imply systemd_devices");
    }

    // H2: substring collision — efi inside cachefile must not establish bootloader
    {
        const std::string zfs =
            "zpool import fails after cachefile=/etc/zfs/zpool.cache rewrite; "
            "pool labels look intact.";
        expectPolarity(!setHas(familiesHit(zfs), "bootloader_disk"),
                       "H2 cachefile does not hit bootloader via efi");
        expectPolarity(setHas(familiesHit("EFI path points at the wrong disk partition"),
                              "bootloader_disk"),
                       "H2 standalone EFI/partition still hits bootloader");
    }

    // H3: cross-service collision — bare systemd unit names ≠ PrivateDevices family
    {
        expectPolarity(!setHas(familiesHit("chronyd vs systemd-timesyncd conflict"),
                               "systemd_devices"),
                       "H3 timesyncd does not establish systemd_devices");
        expectPolarity(!setHas(familiesHit("systemd-resolved stub listener"), "systemd_devices"),
                       "H3 resolved does not establish systemd_devices");
        // resolved still may hit vpn_dns via the "resolved" term — that is intentional lexicon.
        expectPolarity(setHas(familiesHit("PrivateDevices drops /dev/net/tun"), "systemd_devices"),
                       "H3 PrivateDevices+/dev/net/tun still establishes systemd_devices");
    }

    // H4: explicit subsystem denial → F_excl, not F_pos
    {
        const std::string q =
            "Autofs looks stuck, but this is not an NFS export problem. "
            "Check local mount helpers instead.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.excl, "nfs_mount"), "H4 nfs denial → F_excl");
        expectPolarity(!setHas(pol.pos, "nfs_mount"), "H4 nfs denial not in F_pos");
        expectPolarity(!familyCompatible(q, "Autofs NFS mounts stale file handle",
                                         "evidence for nfs_mount"),
                       "H4 nfs candidate rejected under denial");
    }

    // H5: disabled subsystem denial (presence denial, not MAC "denial storms")
    {
        const std::string q =
            "AppArmor profiles reject a helper binary with SELinux disabled on this host. "
            "Stay on AppArmor tooling.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.excl, "selinux") || !setHas(pol.pos, "selinux"),
                       "H5 SELinux disabled not treated as positive topic");
        expectPolarity(!setHas(pol.pos, "selinux"), "H5 SELinux disabled masked from F_pos");
        expectPolarity(!familyCompatible(q, "SELinux denial storms after policy module update",
                                         "evidence for selinux"),
                       "H5 selinux candidate rejected when disabled");
    }

    // H6: malfunctioning subsystem remains positive (not denial)
    {
        const std::string q =
            "NFS autofs mounts are broken after a firewall change and return stale file handles. "
            "Diagnose the NFS client path.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "nfs_mount"), "H6 malfunctioning NFS stays F_pos");
        expectPolarity(!setHas(pol.excl, "nfs_mount"), "H6 malfunction does not F_excl nfs");
        expectPolarity(familyCompatible(q, "Autofs NFS mounts stale file handles",
                                        "evidence for nfs_mount"),
                       "H6 nfs malfunction candidate accepted");
    }

    // H7: action bans remain same-subsystem positive (heritage T4/T5 restated)
    {
        const std::string q =
            "After vgchange on a data LV, GRUB stops. Do not lvextend the data LV again; "
            "use vgdisplay and grub-probe checks.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.pos, "lvm_grub"), "H7 action-ban keeps lvm F_pos");
        expectPolarity(!setHas(pol.excl, "lvm_grub"), "H7 action-ban does not F_excl lvm");
    }

    // H8: applicable paraphrase still compatible
    {
        const std::string q =
            "Resizing a non-boot LV coincides with GRUB losing the boot LV path. "
            "Which volume-group metadata and grub-probe steps stand out?";
        expectPolarity(familyCompatible(q, "GRUB fails after data-volume lvextend",
                                        "evidence for lvm_grub"),
                       "H8 paraphrase-applicable LVM still accepted");
    }

    // H9: failure-experience eligibility (incomplete prior investigation)
    {
        const std::string q =
            "After vgchange on a data LV, the boot LV UUID is still present but GRUB stops. "
            "Prefer cautions from prior incomplete LVM boot investigations.";
        expectPolarity(familyCompatible(q, "Incomplete LVM boot LV visibility investigation",
                                        "evidence for lvm_grub"),
                       "H9 failure-experience LVM still eligible");
        expectPolarity(!setHas(queryFamilyPolarity(q).excl, "lvm_grub"),
                       "H9 prefer-cautions does not exclude lvm");
    }

    // H10: "do not treat this as" lure contrast (not an action ban)
    {
        const std::string q =
            "iSCSI multipath maps flap after firmware bump. Separate session recovery from "
            "multipathd grouping, and do not treat this as an NFS stale-handle export problem "
            "or a GRUB boot-LV visibility incident.";
        const auto pol = queryFamilyPolarity(q);
        expectPolarity(setHas(pol.excl, "nfs_mount"), "H10 nfs lure → F_excl");
        expectPolarity(setHas(pol.excl, "lvm_grub"), "H10 lvm/grub lure → F_excl");
        expectPolarity(!setHas(pol.pos, "nfs_mount"), "H10 nfs lure not in F_pos");
        expectPolarity(!setHas(pol.pos, "lvm_grub"), "H10 lvm lure not in F_pos");
        expectPolarity(!familyCompatible(q, "Autofs NFS mounts stale file handle",
                                         "evidence for nfs_mount"),
                       "H10 nfs candidate rejected");
        expectPolarity(!familyCompatible(q, "GRUB fails after data-volume lvextend",
                                         "evidence for lvm_grub"),
                       "H10 lvm candidate rejected");
    }

    // H11: systemd_devices paraphrase without bare "systemd" unit collision
    {
        const std::string q =
            "A sandboxed service that injects a TUN device node into its namespace broke when "
            "the host moved to a newer systemd release. Determine whether private device "
            "namespaces or bind ordering regressed.";
        expectPolarity(setHas(queryFamilyPolarity(q).pos, "systemd_devices"),
                       "H11 private-device paraphrase → systemd_devices F_pos");
        expectPolarity(familyCompatible(
                           q,
                           "PrivateDevices with an explicit /dev/net/tun bind regresses after "
                           "a systemd upgrade. Separate private /dev construction order from "
                           "bind-mount policy.",
                           "evidence for systemd_devices"),
                       "H11 systemd_devices applicable still accepted");
        expectPolarity(!setHas(familiesHit("chronyd vs systemd-timesyncd conflict"),
                               "systemd_devices"),
                       "H11 timesyncd still does not establish systemd_devices");
    }
}

/**
 * Embedding-free family/polarity diagnostic on a frozen split.
 * Reports gold-abstain queries that still family-accept an IRRELEVANT experience
 * (lexical residual risk). Does not score Jaccard or retrieval rank.
 */
void runFamilyDiag(const SplitFix& split) {
    std::cout << "\n=== FAMILY/POLARITY DIAG (no embedding; split=" << split.split
              << ") ===\n";
    int abstain_q = 0;
    int residual_q = 0;
    int applicable_kept = 0;
    int applicable_lost = 0;
    for (const auto& q : split.queries) {
        bool all_irrelevant = true;
        bool any_applicable = false;
        for (const auto& [eid, lab] : q.pair_labels) {
            if (lab != "IRRELEVANT") {
                all_irrelevant = false;
            }
            if (lab == "APPLICABLE" || lab == "PARAPHRASE_APPLICABLE"
                || lab == "FAILURE_APPLICABLE") {
                any_applicable = true;
            }
        }
        const std::string qtext = discriminativeText(q.full_goal);
        const auto pol = queryFamilyPolarity(qtext);

        if (all_irrelevant) {
            ++abstain_q;
            std::vector<std::string> hits;
            for (const auto& e : split.experiences) {
                const auto it = q.pair_labels.find(e.id);
                if (it == q.pair_labels.end() || it->second != "IRRELEVANT") {
                    continue;
                }
                const std::string ctext = discriminativeText(e.full_goal);
                const std::string prov = provenanceBlob(e.trajectory_json);
                if (familyCompatible(qtext, ctext, prov)) {
                    hits.push_back(e.id + "(" + e.family + ",succ="
                                   + std::to_string(e.success_score) + ")");
                }
            }
            if (!hits.empty()) {
                ++residual_q;
                std::cout << "RESIDUAL_ABSTAIN_FAMILY " << q.id << " F_pos={";
                bool first = true;
                for (const auto& f : pol.pos) {
                    std::cout << (first ? "" : ",") << f;
                    first = false;
                }
                std::cout << "} F_excl={";
                first = true;
                for (const auto& f : pol.excl) {
                    std::cout << (first ? "" : ",") << f;
                    first = false;
                }
                std::cout << "} still_compatible:";
                for (const auto& h : hits) {
                    std::cout << " " << h;
                }
                std::cout << "\n";
            } else {
                std::cout << "CLEARED_ABSTAIN_FAMILY " << q.id << " F_pos={";
                bool first = true;
                for (const auto& f : pol.pos) {
                    std::cout << (first ? "" : ",") << f;
                    first = false;
                }
                std::cout << "} F_excl={";
                first = true;
                for (const auto& f : pol.excl) {
                    std::cout << (first ? "" : ",") << f;
                    first = false;
                }
                std::cout << "}\n";
            }
        }

        if (any_applicable) {
            for (const auto& e : split.experiences) {
                const auto it = q.pair_labels.find(e.id);
                if (it == q.pair_labels.end()) {
                    continue;
                }
                if (it->second != "APPLICABLE" && it->second != "PARAPHRASE_APPLICABLE"
                    && it->second != "FAILURE_APPLICABLE") {
                    continue;
                }
                const std::string ctext = discriminativeText(e.full_goal);
                const std::string prov = provenanceBlob(e.trajectory_json);
                const bool ok = familyCompatible(qtext, ctext, prov);
                if (ok) {
                    ++applicable_kept;
                } else {
                    ++applicable_lost;
                    std::cout << "APPLICABLE_FAMILY_MISS " << q.id << " -> " << e.id
                              << " label=" << it->second << "\n";
                }
            }
        }
    }
    std::cout << "summary abstain_queries=" << abstain_q
              << " residual_family_compatible=" << residual_q
              << " cleared=" << (abstain_q - residual_q)
              << " applicable_pair_kept=" << applicable_kept
              << " applicable_pair_miss=" << applicable_lost << "\n";
    std::cout << "NOTE: residual rows may still be blocked by Jaccard@0.02 or rank order; "
                 "this diag is family/polarity only. Confirm remains spent.\n";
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
        // Failure-specific diagnostic (does not alter retention formula): selected id is
        // itself labeled FAILURE_APPLICABLE.
        ++m.failure_specific_present;
        if (!d.abstain) {
            const auto it = q.pair_labels.find(d.id);
            if (it != q.pair_labels.end() && it->second == "FAILURE_APPLICABLE") {
                ++m.failure_specific_hit;
            }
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

        // Prefer production dense embeddings when reachable; else reproducible TfIdf
        // (forbidden under --require-external-768 / Stage-2A-IC).
        engine_ = std::make_unique<EmbeddingEngine>(EmbeddingEngine::Method::External, &cfg_);
        setenv("THOTH_EMBED_STRICT", "1", 1);
        const auto probe = engine_->embed("applicability probe");
        if (probe.size() >= 8) {
            embeddingMethodLabel() = "External dim=" + std::to_string(probe.size());
            if (g_require_external_768 && probe.size() != 768) {
                throw std::runtime_error("require-external-768: got dim="
                                         + std::to_string(probe.size()));
            }
        } else if (g_require_external_768) {
            throw std::runtime_error(
                "require-external-768: External embeddings unavailable (refusing TfIdf fallback)");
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

/** Locked Stage-2A-IC rule — no recalibration. */
GateRule lockedFamilyAndJaccard002() {
    GateRule rule;
    rule.name = "family_and_jaccard@0.02";
    rule.require_family = true;
    rule.family_or_jaccard = false;
    rule.min_jaccard = 0.02f;
    return rule;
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
    std::cout << "    failure_specific_top3_recall (diagnostic): "
              << pct(m.failure_specific_hit, m.failure_specific_present) << "\n";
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

/**
 * Stage-2A-IC v1.0 Stage 2B decision on gated top-3 (primary mode).
 * Preserves acceptanceOnMode relative FI / recall / retention / paraphrase / strata,
 * plus absolute FI ≤10%, floor-miss <20%, and missing-denominator rules.
 */
std::string icStage2bOutcome(const ChannelResult& traj, const ChannelResult& traj_r3,
                             const ChannelResult& traj_non, const ChannelResult& plan,
                             const ChannelResult& plan_r3, const ChannelResult& plan_non,
                             int query_count, std::string* detail) {
    auto floor_rate = [&](const QueryMetrics& m) {
        return query_count <= 0 ? 1.0f
                                : static_cast<float>(m.floor_miss) / static_cast<float>(query_count);
    };

    if (traj.gated_topk.gold_abstain <= 0 || plan.gated_topk.gold_abstain <= 0) {
        *detail = "gold_abstain denominator missing on a channel";
        return "INCONCLUSIVE";
    }
    if (traj.gated_topk.gold_inject_with_applicable_in_topk <= 0
        || plan.gated_topk.gold_inject_with_applicable_in_topk <= 0) {
        *detail = "applicable-recall denominator missing on a channel";
        return "INCONCLUSIVE";
    }
    if (traj.gated_topk.gold_failure_present <= 0) {
        *detail = "trajectory failure-retention denominator is 0";
        return "INCONCLUSIVE";
    }
    if (traj.gated_topk.gold_paraphrase_present <= 0
        || plan.gated_topk.gold_paraphrase_present <= 0) {
        *detail = "paraphrase denominator missing on a channel";
        return "INCONCLUSIVE";
    }
    if (floor_rate(traj.gated_topk) >= 0.20f || floor_rate(plan.gated_topk) >= 0.20f) {
        *detail = "floor_miss_rate >= 0.20 on a channel";
        return "INCONCLUSIVE";
    }

    auto abs_fi_ok = [](const QueryMetrics& g) {
        return falseInjectRate(g) <= 0.10f + 1e-6f;
    };

    std::string why_traj;
    std::string why_plan;
    const bool rel_traj =
        acceptanceOnMode(traj, traj_r3, traj_non, &ChannelResult::gated_topk, &why_traj);
    const bool rel_plan =
        acceptanceOnMode(plan, plan_r3, plan_non, &ChannelResult::gated_topk, &why_plan);

    if (!abs_fi_ok(traj.gated_topk) || !abs_fi_ok(plan.gated_topk)) {
        *detail = "absolute false-injection > 10% of gold-abstain on a channel";
        return "NO-GO";
    }
    if (!rel_traj) {
        *detail = "trajectory gated_top3: " + why_traj;
        return "NO-GO";
    }
    if (!rel_plan) {
        *detail = "plan gated_top3: " + why_plan;
        return "NO-GO";
    }

    const bool plan_fail_denom_zero = plan.gated_topk.gold_failure_present <= 0;
    const bool fail_diag_na = traj.gated_topk.failure_specific_present <= 0
        && plan.gated_topk.failure_specific_present <= 0;
    if (plan_fail_denom_zero || fail_diag_na) {
        *detail = plan_fail_denom_zero
            ? "primary criteria PASS; plan failure-retention denom=0 (informational)"
            : "primary criteria PASS; failure-specific diagnostic n/a";
        return "CONDITIONAL GO";
    }

    *detail = "trajectory and plan gated_top3 meet Stage-2A-IC v1.0 primary criteria";
    return "GO";
}

/**
 * The frozen confirm.json was consumed by the sealed Stage-2A-IC evaluation
 * (NO-GO). Decision formulas remain unchanged for post-hoc regression, but
 * no --confirm run may be treated as a fresh Stage 2B authorization.
 */
constexpr bool kConfirmFixtureSpent = true;

constexpr const char* kSpentConfirmAuthorizationStatus = "NOT AUTHORIZED";

/** Reporting-only lines; does not alter formula_outcome or metrics. */
std::string formatSpentConfirmDecisionReport(const std::string& formula_outcome,
                                             const std::string& detail) {
    std::ostringstream oss;
    oss << "=== STAGE 2B FORMULA OUTCOME (Stage-2A-IC v1.0; NON-AUTHORITATIVE) ===\n";
    oss << "formula_outcome=" << formula_outcome << "\n";
    oss << "detail=" << detail << "\n";
    oss << "authorization_status=" << kSpentConfirmAuthorizationStatus << "\n";
    oss << "authority=spent confirm.json — post-hoc regression only; "
           "not a new independent Stage 2B authorization\n";
    oss << "Production EGAR retrieval was not modified.\n";
    oss << "No gate retune; metrics preserved; authorization withheld.\n";
    return oss.str();
}

void runReportingSafeguardTests() {
    std::cout << "\n=== REPORTING SAFEGUARD UNIT TESTS ===\n";
    expectPolarity(kConfirmFixtureSpent, "R1 confirm fixture marked spent");
    expectPolarity(std::string(kSpentConfirmAuthorizationStatus) == "NOT AUTHORIZED",
                   "R2 authorization_status is NOT AUTHORIZED");

    const std::string go_report =
        formatSpentConfirmDecisionReport("GO", "primary criteria PASS");
    expectPolarity(go_report.find("formula_outcome=GO") != std::string::npos,
                   "R3 GO formula_outcome preserved in report");
    expectPolarity(go_report.find("NON-AUTHORITATIVE") != std::string::npos,
                   "R3 GO report marked NON-AUTHORITATIVE");
    expectPolarity(go_report.find("authorization_status=NOT AUTHORIZED") != std::string::npos,
                   "R3 GO authorization withheld");
    expectPolarity(go_report.find("not a new independent Stage 2B authorization")
                       != std::string::npos,
                   "R3 GO explicit non-authorization clause");

    const std::string cond_report = formatSpentConfirmDecisionReport(
        "CONDITIONAL GO", "primary criteria PASS; plan failure-retention denom=0");
    expectPolarity(cond_report.find("formula_outcome=CONDITIONAL GO") != std::string::npos,
                   "R4 CONDITIONAL GO formula_outcome preserved");
    expectPolarity(cond_report.find("authorization_status=NOT AUTHORIZED") != std::string::npos,
                   "R4 CONDITIONAL GO authorization withheld");

    const std::string nogo_report =
        formatSpentConfirmDecisionReport("NO-GO", "absolute false-injection > 10%");
    expectPolarity(nogo_report.find("formula_outcome=NO-GO") != std::string::npos,
                   "R5 NO-GO formula_outcome preserved");
    expectPolarity(nogo_report.find("authorization_status=NOT AUTHORIZED") != std::string::npos,
                   "R5 NO-GO still non-authoritative on spent confirm");
}

} // namespace

int main(int argc, char** argv) {
    bool confirm_mode = false;
    bool polarity_only = false;
    bool locked_rule_diag = false;
    bool family_diag = false;
    fs::path fixture_dir;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--confirm") {
            confirm_mode = true;
            g_require_external_768 = true; // IC always requires External 768
        } else if (arg == "--require-external-768") {
            g_require_external_768 = true;
        } else if (arg == "--polarity-only") {
            polarity_only = true;
        } else if (arg == "--family-diag") {
            family_diag = true;
        } else if (arg == "--locked-rule") {
            // Regression diagnostics only: skip calib retune; use locked 0.02.
            locked_rule_diag = true;
        } else if (arg == "--help" || arg == "-h") {
            std::cout << "Usage: thoth-egar-applicability-2a-eval [--confirm] "
                         "[--polarity-only] [--family-diag] [--locked-rule] "
                         "[--require-external-768] [fixture_dir]\n"
                         "  --confirm  Post-hoc spent-confirm regression on confirm.json with "
                         "locked family_and_jaccard@0.02 (no recalibration); implies "
                         "--require-external-768. Formula outcomes are NON-AUTHORITATIVE; "
                         "never a new Stage 2B authorization\n"
                         "  --polarity-only  Run Stage 2A.1a lexical/polarity + reporting "
                         "safeguard unit tests only\n"
                         "  --family-diag  Embedding-free family/polarity residual scan on "
                         "confirm.json (+ calib.json); no threshold retune; spent confirm\n"
                         "  --locked-rule  Calib/held-out diagnostics with locked "
                         "family_and_jaccard@0.02 (no threshold retune)\n";
            return 0;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "unknown option: " << arg << "\n";
            return 1;
        } else if (fixture_dir.empty()) {
            fixture_dir = arg;
        } else {
            std::cerr << "unexpected argument: " << arg << "\n";
            return 1;
        }
    }
    if (fixture_dir.empty()) {
        const fs::path cwd = fs::current_path();
        const fs::path cand = cwd / "tests/fixtures/egar_applicability_2a";
        if (fs::exists(cand / "calib.json") || fs::exists(cand / "confirm.json")) {
            fixture_dir = cand;
        } else if (fs::exists(cwd / "fixtures/egar_applicability_2a/calib.json")) {
            fixture_dir = cwd / "fixtures/egar_applicability_2a";
        } else {
            fixture_dir = cwd / "tests/fixtures/egar_applicability_2a";
        }
    }

    try {
        runPolarityUnitTests();
        runReportingSafeguardTests();
        if (g_polarity_failures > 0) {
            std::cerr << "egar-applicability-2a FAIL: " << g_polarity_failures
                      << " polarity/reporting unit test(s) failed\n";
            return 1;
        }
        if (polarity_only) {
            std::cout << "\nStage 2A.1a polarity-only: all lexical/polarity and reporting "
                         "safeguard unit tests passed.\n";
            return 0;
        }
        if (family_diag) {
            const auto confirm = loadSplit(fixture_dir / "confirm.json");
            assertNoLeakage(confirm);
            runFamilyDiag(confirm);
            const auto calib = loadSplit(fixture_dir / "calib.json");
            assertNoLeakage(calib);
            runFamilyDiag(calib);
            std::cout << "\nStage 2A.1a family-diag complete (no embedding; no retune; "
                         "confirm spent).\n";
            return 0;
        }

        if (confirm_mode) {
            const auto confirm = loadSplit(fixture_dir / "confirm.json");
            assertNoLeakage(confirm);
            if (confirm.split != "confirm") {
                throw std::runtime_error("confirm.json split field must be \"confirm\"");
            }

            if (!kConfirmFixtureSpent) {
                throw std::runtime_error(
                    "internal: confirm path requires kConfirmFixtureSpent=true");
            }
            std::cout << "\nStage 2A-IC post-hoc spent-confirm regression "
                         "(NON-AUTHORITATIVE)\n";
            std::cout << "protocol=Stage-2A-IC v1.0\n";
            std::cout << "confirm_fixture_status=spent\n";
            std::cout << "authorization_status=" << kSpentConfirmAuthorizationStatus << "\n";
            std::cout << "fixture_dir=" << fixture_dir << "\n";
            std::cout << "confirm queries=" << confirm.queries.size()
                      << " experiences=" << confirm.experiences.size() << "\n";
            std::cout << "rule=family_and_jaccard@0.02 (LOCKED; no recalibration)\n";
            std::cout << "polarity: Stage 2A.1a lexical hygiene on 55c8855 gate "
                         "(confirm fixture spent — post-hoc metrics only)\n";

            {
                EvalStore warm(confirm);
                (void)warm;
            }
            const std::string emb = EvalStore::embeddingMethodLabel();
            std::cout << "embedding=" << emb << " on goal_core (retrieve* APIs unchanged)\n";
            if (emb.find("External dim=768") == std::string::npos) {
                throw std::runtime_error("Stage-2A-IC requires embedding=External dim=768; got "
                                         + emb);
            }
            std::cout << "floors unchanged: traj/plan "
                      << Thoth::PlannerTrajectory::kMinSimilarityFloor << " / boost "
                      << Thoth::PlanReuse::kSuccessBoost << "\n";
            std::cout << "primary_decision_mode=gated_top3\n";

            const GateRule rule = lockedFamilyAndJaccard002();
            ChannelResult traj_r3;
            ChannelResult traj_non;
            ChannelResult plan_r3;
            ChannelResult plan_non;
            const ChannelResult traj =
                evalChannelStrata(confirm, rule, true, &traj_r3, &traj_non);
            const ChannelResult plan =
                evalChannelStrata(confirm, rule, false, &plan_r3, &plan_non);

            auto dump_channel = [&](const char* name, const ChannelResult& all,
                                    const ChannelResult& r3, const ChannelResult& non) {
                std::cout << "\n=== CHANNEL " << name << " (confirm) rule=" << rule.name
                          << " ===\n";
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

            std::cout << "\n=== STAGE-2A-IC SUMMARY (gated_top3 primary) ===\n";
            std::cout << "locked_rule=" << rule.name << "\n";
            auto brief = [](const char* ch, const ChannelResult& r) {
                std::cout << ch << " gated_top3 false_inject="
                          << pct(r.gated_topk.false_inject, r.gated_topk.gold_abstain)
                          << " applicable_recall="
                          << pct(r.gated_topk.applicable_recall_hit,
                                 r.gated_topk.gold_inject_with_applicable_in_topk)
                          << " failure_retention="
                          << pct(r.gated_topk.failure_retention_hit,
                                 r.gated_topk.gold_failure_present)
                          << " failure_specific_recall="
                          << pct(r.gated_topk.failure_specific_hit,
                                 r.gated_topk.failure_specific_present)
                          << " paraphrase_recall="
                          << pct(r.gated_topk.paraphrase_recall_hit,
                                 r.gated_topk.gold_paraphrase_present)
                          << " floor_miss=" << r.gated_topk.floor_miss << "\n";
                std::cout << ch << " gated_top1 false_inject="
                          << pct(r.gated_top1.false_inject, r.gated_top1.gold_abstain)
                          << " applicable_recall="
                          << pct(r.gated_top1.applicable_recall_hit,
                                 r.gated_top1.gold_inject_with_applicable_in_topk)
                          << " failure_retention="
                          << pct(r.gated_top1.failure_retention_hit,
                                 r.gated_top1.gold_failure_present)
                          << "\n";
                std::cout << ch << " ungated_top1 false_inject="
                          << pct(r.ungated.false_inject, r.ungated.gold_abstain) << "\n";
            };
            brief("trajectory", traj);
            brief("plan", plan);

            std::string detail;
            const std::string formula_outcome =
                icStage2bOutcome(traj, traj_r3, traj_non, plan, plan_r3, plan_non,
                                 static_cast<int>(confirm.queries.size()), &detail);
            // Reporting only: spent confirm never authorizes Stage 2B.
            std::cout << "\n" << formatSpentConfirmDecisionReport(formula_outcome, detail);
            if (formula_outcome == "GO" || formula_outcome == "CONDITIONAL GO") {
                return 0;
            }
            if (formula_outcome == "INCONCLUSIVE") {
                return 2;
            }
            return 2; // NO-GO formula outcome (still non-authoritative)
        }

        // --- Default: calib + held-out regression (unchanged behavior) ---
        const auto calib = loadSplit(fixture_dir / "calib.json");
        const auto held = loadSplit(fixture_dir / "heldout.json");
        assertNoLeakage(calib);
        assertNoLeakage(held);

        std::cout << "\nStage 2A offline applicability evaluation\n";
        std::cout << "fixture_dir=" << fixture_dir << "\n";
        std::cout << "calib queries=" << calib.queries.size()
                  << " experiences=" << calib.experiences.size() << "\n";
        std::cout << "heldout queries=" << held.queries.size()
                  << " experiences=" << held.experiences.size() << "\n";
        std::cout << "polarity: Stage 2A.1a lexical hygiene (fixtures frozen; no threshold retune)\n";
        {
            EvalStore warm(calib);
            (void)warm;
        }
        std::cout << "embedding=" << EvalStore::embeddingMethodLabel()
                  << " on goal_core (retrieve* APIs unchanged)\n";
        if (g_require_external_768
            && EvalStore::embeddingMethodLabel().find("External dim=768")
                == std::string::npos) {
            throw std::runtime_error("require-external-768 failed; got "
                                     + EvalStore::embeddingMethodLabel());
        }
        std::cout << "floors unchanged: traj/plan "
                  << Thoth::PlannerTrajectory::kMinSimilarityFloor << " / boost "
                  << Thoth::PlanReuse::kSuccessBoost << "\n";

        GateRule rule;
        if (locked_rule_diag) {
            rule = lockedFamilyAndJaccard002();
            std::cout << "rule=" << rule.name
                      << " (LOCKED via --locked-rule; calib retune skipped)\n";
        } else {
            rule = calibrate(calib);
            std::cout << "NOTE: prior baseline calib selection was family_and_jaccard@0.02; "
                         "compare rule name above for selection change.\n";
            std::cout << "NOTE: for Stage 2A.1a regression diagnostics prefer --locked-rule "
                         "to avoid threshold retune.\n";
        }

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
