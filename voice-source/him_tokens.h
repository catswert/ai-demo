/* Fixed token ids, HIM_MODEL_SPEC.md section 2.2 and model/tokenizer.py.
 * Line number in vocab.txt = id. Ids 30-35 and the piece range were
 * proposed by Session A on Nov 28 and wait for the owner's OK; model.bin's
 * "config" section carries the same numbers (tokens.*). */
#ifndef HIM_TOKENS_H
#define HIM_TOKENS_H

enum {
  HIM_TOK_PAD = 0, HIM_TOK_BOS = 1, HIM_TOK_EOS = 2, HIM_TOK_NL = 3,
  HIM_TOK_PERIOD = 4, HIM_TOK_COMMA = 5, HIM_TOK_BANG = 6, HIM_TOK_QMARK = 7,
  HIM_TOK_GRUMPY = 8, HIM_TOK_RAGE = 9, HIM_TOK_SULK = 10, HIM_TOK_SMUG = 11, HIM_TOK_SHOCK = 12,
  HIM_TOK_SHOUT = 13, HIM_TOK_SHOUT_END = 14,
  HIM_TOK_BOOT = 15, HIM_TOK_POKE = 16, HIM_TOK_IGNORED = 17,
  HIM_TOK_OTHERPOKE = 18,          /* the other character was just tapped (proposed Dec 8) */
  /* 19-21 reserved */
  HIM_TOK_RANT = 22, HIM_TOK_SHIFT = 23, HIM_TOK_ESCALATE = 24, HIM_TOK_CALM = 25, HIM_TOK_QUIET = 26,
  HIM_TOK_YELL1 = 27, HIM_TOK_YELL2 = 28, HIM_TOK_YELL3 = 29,
  HIM_TOK_SOLO = 30, HIM_TOK_DUO = 31, HIM_TOK_LINK = 32, HIM_TOK_UNLINK = 33,
  HIM_TOK_EOT = 34,                /* end of turn (model output) */
  HIM_TOK_SPELL = 35,              /* spelling fallback: <SPELL> then letter pieces */
  HIM_TOK_BRIGHT = 36, HIM_TOK_FOND = 37, HIM_TOK_SCARED = 38, HIM_TOK_ANNOYED = 39,   /* Emily's moods (proposed Dec 8); she shares <SHOCK> */
  /* 40-41 reserved */
  HIM_TOK_FIRST_PIECE = 42,        /* letter pieces a..z and the apostrophe */
  HIM_TOK_FIRST_WORD = 69
};

#endif
