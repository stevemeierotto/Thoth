# EGAR sealed materials — location index (no sealed payload in git)

**Sealed adjudication keys and reviewer materials with hidden answers are not stored in this repository.**

## Durable storage (outside git)

| Copy | Path |
|------|------|
| **Primary (archive disk)** | `/mnt/THOTH_ARCHIVE/Apollo_Backup_2026-11-24/egar_research_sealed/ev1_c0c1_2026-11-28/` |
| Home mirror | `/home/steve/egar_research_sealed/ev1_c0c1_2026-11-28/` |

Each copy contains:
- `r3_sealed_keys/` — R3 sealed adjudication key xlsx (+ checksum list)
- `ev1_sealed_reviewer/` — EV-1 sealed scoring guide / reviewer package
- `frozen_acquisition/memory.db` — verified durable backup of frozen acquisition DB (SHA-256 `50f5d897c0194725e41eec3802016ca6b25da2f4ece62959e77fdfa02ccadb8f`)
- `SHA256SUMS.txt` — verified digests for that tree

## Ordinary in-repo research archive

Blind responses, reports, harness/fixture pointers, and the formal-tree provenance gap:
[`docs/egar_ev1_c0c1_v1/`](../egar_ev1_c0c1_v1/)

## Rule

Do not commit sealed xlsx, sealed scoring briefs, or mixed reviewer zips that embed hidden answers into Thoth git.
