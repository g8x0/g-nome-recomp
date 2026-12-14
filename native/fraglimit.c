/* Frag limit 1..20 on the multiplayer setup screen (1997: 1..10).

   How the original does it (G-NOME.BIN, read 2026-12-14):
   - The value is G1986 itself: 0 = Unlimited, 1..10 = that many kills. Nothing maps an index: the host's
     setup screen keeps G1986, 7746/7747 send it as word 6 of message 1008, a joiner's 7745 copies it back
     into G1986, and every copy's mission start calls 5953(G1982, G1986, ..), which turns 0 into 10000 and
     5952 copies the value into G2039[0..7]; 5947 counts G2039[player] down per kill and ends the match at 0.
   - The "dropdown" (sprite 7591, the down-arrow box under Frag Limit) is a cycling button: a click runs 7546,
     G1986 = (G1986 + 1) % 11, then run_list_item 7590 G1986 + text_set 7592 shows the new value. 7543 (screen
     set-up) and 7547 (Deathmatch/Cooperative: 10 or 0) show it the same way.
   - List 7590 (type 14) is 11 `format` statements (0xC0, 50 bytes each) that print a constant string into
     string variable 16: item 0 "Unlimited", items 1..10 "1".."10". A constant string is 0x8000 | its offset
     in the title's string table (BIN key 4).

   What this does, once, on the first run of 7543/7546/7547 (before the script):
   - list 7590 gets 21 items: the original 11 records, then 10 more whose string is "11".."20". Those strings
     are already in key 4 as the tails of other strings ("HOMP11", "TAR-12", "F13".."F19", "GAUS20"), so the
     new records point there; nothing is added to the title. The list goes in through RTLIB32's own resource
     slot (RtGetResource 0x1001182D: +0 data, +4 size). A type 14 resource is never unloaded (its unload case
     in 0x10010B82 is empty) and its loader (0x100114E5) keeps a non-zero +0, so the slot stays ours.
   - script 7546's modulus 11 (`push 11; %`) becomes 21 in the title's script buffer, so the click runs
     Unlimited, 1, .. 20, Unlimited.
   Message 1008 carries the value, not a list index, so 1..10 mean the same to an unpatched copy, and an
   unpatched joiner given 11..20 still plays to that limit (5953/5947 take any number). Only an unpatched
   copy's own setup screen cannot show 11..20 (its list has no such item; the box keeps its old text).
   GNOME_FRAG_LIMITS=0 keeps the original list and click. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "recomp_trace.h"
#include "win32hle.h"

void *hle_alloc(uint32_t n);   /* graphics.c: guest-visible, zeroed */

void sub_1001186A(void);   /* RTLIB32 load resource (id, type) if its slot is empty: stdcall */

#define RT() MEM32(0x10054788u)
#define SLOT(id) (MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) ? \
                  MEM32(RT() + 0x3167u + 4u * ((uint32_t)(id) / 0x1528u)) + 12u * ((uint32_t)(id) % 0x1528u) : 0u)

enum { LIST = 7590, CLICK = 7546, ITEM = 50, OLD_ITEMS = 11, NEW_ITEMS = 21 };

/* Key 4 offsets of "11".."20" (tails of longer strings, found with r32script.py BinFile key 4). */
static const uint16_t kTail[10] = { 0x19E, 0x1D6, 0xAEB, 0xAEF, 0xAF3, 0xAF7, 0xAFB, 0xAFF, 0xB03, 0x16C };

static uint32_t load(uint32_t id, uint32_t type) {     /* stdcall from the host, guest registers kept */
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, ebx = g_ebx, esp = g_esp, ebp = g_ebp, esi = g_esi, edi = g_edi, cur = g_cur_func;
    g_esp -= 4; MEM32(g_esp) = type;
    g_esp -= 4; MEM32(g_esp) = id;
    g_esp -= 4; MEM32(g_esp) = 0;                                       /* return address: ret 8 pops it */
    sub_1001186A();
    uint32_t r = g_eax;
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_ebx = ebx; g_esp = esp; g_ebp = ebp; g_esi = esi; g_edi = edi; g_cur_func = cur;
    return r;
}

static void patch(void) {
    uint32_t ls = SLOT(LIST), cs;
    if (!ls || !load(LIST, 14) || !(cs = SLOT(CLICK)) || !load(CLICK, 19)) {
        fprintf(stderr, "[fraglimit] resources not there, original list kept\n"); fflush(stderr); return;
    }
    uint32_t lp = MEM32(ls), lsz = MEM32(ls + 4u), cp = MEM32(cs), csz = MEM32(cs + 4u);
    /* The original list: 11 format records, item 10 = "10". The click script: one `push 11; %`. */
    if (lsz != OLD_ITEMS * ITEM || MEM16(lp) != 0xC0u || MEM16(lp + 10u * ITEM) != 0xC0u) {
        fprintf(stderr, "[fraglimit] list %d is not the 1997 one (%u bytes), left alone\n", LIST, lsz); fflush(stderr); return;
    }
    static const uint8_t mod11[] = { 0x01, 0x0B, 0x00, 0x00, 0x00, 0x16 };
    uint32_t at = 0, hits = 0;
    for (uint32_t i = 0; i + sizeof mod11 <= csz; i++)
        if (!memcmp((const void *)ADDR(cp + i), mod11, sizeof mod11)) { at = cp + i; hits++; }
    if (hits != 1) { fprintf(stderr, "[fraglimit] script %d: %u modulus sites, left alone\n", CLICK, hits); fflush(stderr); return; }

    uint8_t *list_buf = hle_alloc(NEW_ITEMS * ITEM);
    memcpy(list_buf, (const void *)ADDR(lp), OLD_ITEMS * ITEM);
    for (int n = 11; n <= 20; n++) {
        uint8_t *rec = list_buf + n * ITEM;
        memcpy(rec, list_buf + 10 * ITEM, ITEM);                            /* "10"'s record, another string */
        uint32_t ref = 0x8000u | kTail[n - 11];
        memcpy(rec + 6, &ref, 4);
    }
    MEM32(ls) = hle_va(list_buf);
    MEM32(ls + 4u) = NEW_ITEMS * ITEM;
    MEM8(at + 1u) = NEW_ITEMS;
    fprintf(stderr, "[fraglimit] frag limit choices Unlimited, 1..20 (list %d: %u items, script %d mod %d)\n",
            LIST, NEW_ITEMS, CLICK, NEW_ITEMS); fflush(stderr);
}

/* From gnome_exec_script (timertrace.c), before each script runs. Also logs the limit each mission starts
   with (5953 gets G1986; one line a mission) and, with GNOME_TRACE_FRAGS=1, every frag count-down (5947,
   G2039 before it) and the win/lose calls it makes (2246/2249). */
#define G(n) MEM32(RT() + 0x3E2Fu + 4u * (uint32_t)(n))
void gnome_fraglimit_enter(uint32_t sid) {
    static int state = -1, trace = -1;                   /* state: -1 not yet, 1 on, 0 off or done */
    if (!RT()) return;
    if (sid == 5953) {
        fprintf(stderr, "[fraglimit] mission frag limit %u (G1986; 0 = none)\n", G(1986)); fflush(stderr);
    }
    if (trace < 0) { const char *e = getenv("GNOME_TRACE_FRAGS"); trace = e && *e == '1'; }
    if (trace && (sid == 5947 || sid == 2246 || sid == 2249)) {
        fprintf(stderr, "[fraglimit] script %u, G2039 = %d %d %d %d %d %d %d %d\n", sid, (int32_t)G(2039), (int32_t)G(2040),
                (int32_t)G(2041), (int32_t)G(2042), (int32_t)G(2043), (int32_t)G(2044), (int32_t)G(2045), (int32_t)G(2046));
        fflush(stderr);
    }
    if (state == 0 || (sid != 7543 && sid != CLICK && sid != 7547)) return;
    if (state < 0) { const char *e = getenv("GNOME_FRAG_LIMITS"); state = (e && *e == '0') ? 0 : 1; if (!state) return; }
    state = 0;
    patch();
}
