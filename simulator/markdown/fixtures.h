#pragma once
/* Normal samples fit 672 bytes; codex is an explicit full-source simulator preview. */
const char *sv_md_sample(unsigned index);
const char *sv_md_sample_name(unsigned index);

void sv_md_sample_select(unsigned index);
const char *sv_md_sim_full_reply(const char *preview);
