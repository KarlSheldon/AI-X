#include "wb_port.h"
#include "k68_kernel.h"
#include "workbench_apps.h"
#include "datatypes/datatypes.h"
#include "libraries/amigaguide.h"
#include "libraries/asl.h"
#include "libraries/gadtools.h"
#include "libraries/diskfont.h"
#include "graphics/layers.h"
#include "intuition/intuition.h"
#include "utility/date.h"

/* Clean-room Workbench 3.1/3.2 Utilities & System Applications:
 *   MultiView, Clock (Analog/Digital), More, Say, AmigaGuide,
 *   Format, HDToolBox, FixFonts, Intellifont */

/* ==================== MultiView (Datatypes Viewer) ==================== */
typedef struct mv_state {
    dt_object_t *dto;
    ag_doc_t *ag;
    struct Window *win;
    char path[160];
    int scroll_y;
} mv_state_t;

static void mv_free(mv_state_t *ms) {
    if (!ms) return;
    if (ms->dto && ms->dto->dt_GroupID == GID_SOUND) dt_stop_sound();
    if (ms->dto) DisposeDTObject(ms->dto);
    if (ms->ag) ag_free(ms->ag);
    wb_free(ms);
}

static void mv_draw(struct Window *w, struct RastPort *rp) {
    mv_state_t *ms = (mv_state_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFEEEEECU);
    if (!ms || !ms->dto) {
        gfx_draw_text_argb(rp, 14, 28, "MultiView: No file loaded. Use Project -> Open.", -1, 0xFF000000U, 0, FALSE);
        return;
    }
    char hdr[160];
    wb_snprintf(hdr, sizeof(hdr), "[%s] %s", ms->dto->dt_Type.dtn_Header.dth_BaseName, ms->path);
    gfx_fill_rect_argb(rp, 0, 0, iw, 18, 0xFF2B4C7EU);
    gfx_draw_text_argb(rp, 6, 13, hdr, -1, 0xFFFFFFFFU, 0, FALSE);

    if (ms->dto->dt_GroupID == GID_PICTURE || ms->dto->dt_GroupID == GID_ANIMATION) {
        ULONG *px = ms->dto->pic_argb;
        ULONG pw = ms->dto->pic_w, ph = ms->dto->pic_h;
        if (ms->dto->dt_GroupID == GID_ANIMATION && ms->dto->anim_count > 0) {
            int f = ms->dto->anim_cur % ms->dto->anim_count;
            px = ms->dto->anim_frames[f].argb;
            pw = ms->dto->anim_frames[f].w;
            ph = ms->dto->anim_frames[f].h;
        }
        if (px && pw && ph) {
            LONG ox = (iw > (LONG)pw) ? (iw - (LONG)pw) / 2 : 0;
            LONG oy = 22 + ((ih - 22 > (LONG)ph) ? (ih - 22 - (LONG)ph) / 2 : 0);
            gfx_blit_argb_alpha(rp, ox, oy, (LONG)pw, (LONG)ph, px, (LONG)pw);
        }
    } else if (ms->dto->dt_GroupID == GID_SOUND) {
        char si[96];
        wb_snprintf(si, sizeof(si), "%u Hz, %u-bit, %u smp",
                    (unsigned)ms->dto->pcm_rate, (unsigned)ms->dto->pcm_bits, (unsigned)ms->dto->pcm_len);
        gfx_draw_text_argb(rp, 10, 35, si, -1, 0xFF000000U, 0, FALSE);
        gfx_fill_rect_argb(rp, iw - 118, 22, 50, 18, 0xFFCCCCCCU);
        gfx_draw_bevel(rp, iw - 118, 22, 50, 18, FALSE, 0xFFFFFFFFU, 0xFF000000U);
        gfx_draw_text_argb(rp, iw - 109, 35, "Play", -1, 0xFF000000U, 0, FALSE);
        gfx_fill_rect_argb(rp, iw - 62, 22, 50, 18, 0xFFCCCCCCU);
        gfx_draw_bevel(rp, iw - 62, 22, 50, 18, FALSE, 0xFFFFFFFFU, 0xFF000000U);
        gfx_draw_text_argb(rp, iw - 53, 35, "Stop", -1, 0xFF000000U, 0, FALSE);
        LONG wy = 48, wh = ih - 62, ww = iw - 24;
        if (wh > 20 && ww > 20 && ms->dto->pcm_samples) {
            gfx_fill_rect_argb(rp, 12, wy, ww, wh, 0xFF0E1B2AU);
            gfx_draw_line_argb(rp, 12, wy + wh / 2, 12 + ww, wy + wh / 2, 0xFF225544U);
            for (LONG x = 0; x < ww; x++) {
                ULONG idx = (ULONG)((uint64_t)x * ms->dto->pcm_len / (ULONG)ww);
                int s = (int)ms->dto->pcm_samples[idx] - 128;
                LONG py = wy + wh / 2 - (s * (wh / 2 - 4)) / 128;
                gfx_draw_line_argb(rp, 12 + x, wy + wh / 2, 12 + x, py, 0xFF55FF88U);
            }
        }
    } else if (ms->ag) {
        ag_render(ms->ag, rp, 0, 20, iw, ih - 20);
    } else if (ms->dto->text_buf) {
        LONG py = 34 - ms->scroll_y;
        const char *p = ms->dto->text_buf;
        while (*p && py < ih + 12) {
            const char *nl = wb_strchr(p, '\n');
            int len = nl ? (int)(nl - p) : (int)wb_strlen(p);
            if (len > 90) len = 90;
            if (py >= 28) gfx_draw_text_argb(rp, 8, py, p, len, 0xFF101010U, 0, FALSE);
            py += 14;
            if (!nl) break;
            p = nl + 1;
        }
    }
}

static void mv_tick(struct Window *w) {
    mv_state_t *ms = (mv_state_t *)w->UserData;
    if (ms && ms->dto && ms->dto->dt_GroupID == GID_ANIMATION && ms->dto->anim_count > 1) {
        ms->dto->anim_cur = (ms->dto->anim_cur + 1) % ms->dto->anim_count;
        w->NeedsRedraw = TRUE;
    }
}
static void mv_event(struct Window *w, struct IntuiMessage *m) {
    mv_state_t *ms = (mv_state_t *)w->UserData;
    if (!ms) return;
    if (m->Class == IDCMP_CLOSEWINDOW) {
        w->UserData = NULL;
        if (ms->dto && ms->dto->dt_GroupID == GID_SOUND) dt_stop_sound();
        CloseWindow(w);
        mv_free(ms);
        return;
    }
    if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        LONG ix = m->MouseX - w->BorderLeft;
        LONG iy = m->MouseY - w->BorderTop;
        LONG iw = w->Width - w->BorderLeft - w->BorderRight;
        if (ms->ag && ag_click(ms->ag, ix, iy)) {
            intuition_redraw_window(w);
        } else if (ms->dto && ms->dto->dt_GroupID == GID_SOUND) {
            if (ix >= iw - 62 && ix < iw - 12 && iy >= 22 && iy < 40) {
                dt_stop_sound();
            } else if ((ix >= iw - 118 && ix < iw - 68 && iy >= 22 && iy < 40) || iy >= 48) {
                dt_play_sound(ms->dto);
            }
        }
    } else if (m->Class == IDCMP_RAWKEY) {
        if ((m->Code & 0xFFU) == 0x45U && ms->dto && ms->dto->dt_GroupID == GID_SOUND) {
            dt_stop_sound();
        }
    } else if (m->Class == IDCMP_MOUSEMOVE) {
        ms->scroll_y = (int)((w->VScrollInfo.VertPot * 300U) / MAXPOT);
        intuition_redraw_window(w);
    }
}
static void mv_close(struct Window *w) {
    mv_state_t *ms = (mv_state_t *)w->UserData;
    w->UserData = NULL;
    if (ms && ms->dto && ms->dto->dt_GroupID == GID_SOUND) dt_stop_sound();
    CloseWindow(w);
    mv_free(ms);
}

void wb_app_multiview(const char *path) {
    char chosen[160] = "";
    if (path && path[0]) wb_strncpy(chosen, path, 159);
    else {
        struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, NULL);
        if (fr) {
            if (AslRequest(fr, NULL) && fr->fr_File[0]) {
                wb_snprintf(chosen, sizeof(chosen), "%s/%s", fr->fr_Drawer, fr->fr_File);
            }
            FreeAslRequest(fr);
        }
        if (!chosen[0]) wb_strcpy(chosen, "SYS:Samples/boing.ilbm");
    }
    mv_state_t *ms = (mv_state_t *)wb_zalloc(sizeof(mv_state_t));
    wb_strncpy(ms->path, chosen, 159);
    ms->dto = NewDTObjectA(chosen, NULL);
    if (ms->dto && ms->dto->is_amigaguide && ms->dto->text_buf) {
        ms->ag = ag_load_memory(chosen, ms->dto->text_buf, (int)ms->dto->text_len);
    }

    char ttl[180]; wb_snprintf(ttl, sizeof(ttl), "MultiView - %s", chosen);
    struct TagItem wt[] = {
        { WA_Left, 88 }, { WA_Top, 500 }, { WA_Width, 360 }, { WA_Height, 244 },
        { WA_Title, (ULONG)(uintptr_t)ttl },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_HASZOOM | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_VSCROLL | WFLG_ACTIVATE },
        { WA_UserData, (ULONG)(uintptr_t)ms }, { TAG_DONE, 0 }
    };
    ms->win = OpenWindowTagList(NULL, wt);
    if (ms->win) {
        ms->win->OnRedraw = mv_draw; ms->win->OnEvent = mv_event;
        ms->win->OnClose = mv_close; ms->win->OnTick = mv_tick;
        if (ms->dto && ms->dto->dt_GroupID == GID_SOUND) dt_play_sound(ms->dto);
    } else mv_free(ms);
    intuition_redraw_all();
}

void wb_app_amigaguide(const char *path) { wb_app_multiview((path && path[0]) ? path : "SYS:Samples/welcome.guide"); }
void wb_app_more(const char *path)       { wb_app_multiview((path && path[0]) ? path : "SYS:Samples/readme.txt"); }

/* ==================== Clock (Classic AmigaOS 3.1 Analog + Digital) ==================== */
static const int8_t g_sin60[60] = {
     0, 10, 21, 31, 41, 50, 59, 67, 74, 81, 87, 91, 95, 98, 99,
   100, 99, 98, 95, 91, 87, 81, 74, 67, 59, 50, 41, 31, 21, 10,
     0,-10,-21,-31,-41,-50,-59,-67,-74,-81,-87,-91,-95,-98,-99,
  -100,-99,-98,-95,-91,-87,-81,-74,-67,-59,-50,-41,-31,-21,-10
};
static const int8_t g_cos60[60] = {
   100, 99, 98, 95, 91, 87, 81, 74, 67, 59, 50, 41, 31, 21, 10,
     0,-10,-21,-31,-41,-50,-59,-67,-74,-81,-87,-91,-95,-98,-99,
  -100,-99,-98,-95,-91,-87,-81,-74,-67,-59,-50,-41,-31,-21,-10,
     0, 10, 21, 31, 41, 50, 59, 67, 74, 81, 87, 91, 95, 98, 99
};

static BOOL g_clock_digital = FALSE;
static void clock_draw(struct Window *w, struct RastPort *rp) {
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFAAAAAAU);
    ULONG ep = wb_unix_time();
    struct ClockData cd;
    Amiga2Date(ep > 252460800U ? ep - 252460800U : 0, &cd);
    if (g_clock_digital) {
        char tb[32]; wb_snprintf(tb, sizeof(tb), "%02u:%02u:%02u", cd.hour, cd.min, cd.sec);
        gfx_fill_rect_argb(rp, 10, ih / 2 - 22, iw - 20, 44, 0xFF002244U);
        gfx_draw_bevel(rp, 10, ih / 2 - 22, iw - 20, 44, TRUE, 0xFFFFFFFFU, 0xFF000000U);
        gfx_draw_text_argb(rp, iw / 2 - 26, ih / 2 + 5, tb, -1, 0xFF55FF88U, 0, FALSE);
        return;
    }
    LONG dial_h = ih - 18;
    if (dial_h < 40) dial_h = ih;
    LONG cx = iw / 2, cy = dial_h / 2;
    LONG r = (iw < dial_h ? iw : dial_h) / 2 - 8;
    if (r < 20) r = 20;
    SetAPen(rp, 2); DrawEllipse(rp, cx, cy, r, r);
    SetAPen(rp, 1); DrawEllipse(rp, cx, cy, r + 1, r + 1);
    for (int i = 0; i < 12; i++) {
        int a = i * 5;
        LONG x0 = cx + (g_sin60[a] * (r - 8)) / 100, y0 = cy - (g_cos60[a] * (r - 8)) / 100;
        LONG x1 = cx + (g_sin60[a] * (r - 2)) / 100, y1 = cy - (g_cos60[a] * (r - 2)) / 100;
        gfx_draw_line_argb(rp, x0, y0, x1, y1, 0xFF000000U);
    }
    int ha = ((cd.hour % 12) * 5 + cd.min / 12) % 60;
    gfx_draw_line_argb(rp, cx, cy, cx + (g_sin60[ha] * (r * 5 / 10)) / 100, cy - (g_cos60[ha] * (r * 5 / 10)) / 100, 0xFF000000U);
    gfx_draw_line_argb(rp, cx, cy, cx + (g_sin60[cd.min % 60] * (r * 7 / 10)) / 100, cy - (g_cos60[cd.min % 60] * (r * 7 / 10)) / 100, 0xFF0044AAU);
    gfx_draw_line_argb(rp, cx, cy, cx + (g_sin60[cd.sec % 60] * (r * 8 / 10)) / 100, cy - (g_cos60[cd.sec % 60] * (r * 8 / 10)) / 100, 0xFFDD2222U);
    char ds[24]; wb_snprintf(ds, sizeof(ds), "%04u-%02u-%02u", cd.year, cd.month, cd.mday);
    gfx_draw_text_argb(rp, cx - 32, ih - 5, ds, -1, 0xFF000000U, 0, FALSE);
}
static void clock_ev(struct Window *w, struct IntuiMessage *m) {
    if (m->Class == IDCMP_CLOSEWINDOW) CloseWindow(w);
    else if (m->Class == IDCMP_MOUSEBUTTONS && (m->Code & 0x7FFFU) == SELECTDOWN) {
        g_clock_digital = !g_clock_digital; intuition_redraw_window(w);
    }
}
static void clock_tick(struct Window *w) {
    static ULONG last_clk_sec = 0;
    ULONG cur = wb_unix_time();
    if (cur != last_clk_sec) { last_clk_sec = cur; w->NeedsRedraw = TRUE; }
}

void wb_app_clock(void) {
    struct TagItem wt[] = {
        { WA_Left, 760 }, { WA_Top, 42 }, { WA_Width, 170 }, { WA_Height, 188 },
        { WA_MinWidth, 110 }, { WA_MinHeight, 110 },
        { WA_Title, (ULONG)(uintptr_t)"Clock" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = clock_draw; w->OnEvent = clock_ev; w->OnTick = clock_tick; }
    intuition_redraw_all();
}

/* ==================== Say / Format / DiskCopy / Find / Help / NoFastMem / UnArc / Installer ==================== */
static ULONG say_speak(const char *phrase, int pitch_pct, int speed_pct) {
    if (!phrase || !phrase[0]) phrase = "Amiga Workbench 3.2 ready";
    if (pitch_pct < 50) pitch_pct = 50;
    if (pitch_pct > 200) pitch_pct = 200;
    if (speed_pct < 50) speed_pct = 50;
    if (speed_pct > 200) speed_pct = 200;
    const ULONG rate = 11025U;
    const ULONG max_samp = 16384U;
    UBYTE *pcm = (UBYTE *)wb_malloc(max_samp);
    ULONG n = 0;
    if (pcm) {
        ULONG phase1 = 0, phase2 = 0, lfsr = 0xACE1U;
        for (const char *p = phrase; *p && n + 480U <= max_samp; p++) {
            char c = *p;
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            if (c == ' ' || c == '.' || c == ',' || c == '!' || c == '?') {
                ULONG sil = ((c == ' ') ? 360U : 600U) * 100U / (ULONG)speed_pct;
                if (n + sil > max_samp) sil = max_samp - n;
                wb_memset(pcm + n, 128, sil);
                n += sil;
                continue;
            }
            ULONG f0 = 135U, f1 = 500U, dur = 420U;
            BOOL fricative = FALSE;
            if (c == 'a')      { f0 = 140U; f1 = 720U;  dur = 680U; }
            else if (c == 'e') { f0 = 152U; f1 = 540U;  dur = 640U; }
            else if (c == 'i') { f0 = 165U; f1 = 320U;  dur = 620U; }
            else if (c == 'o') { f0 = 130U; f1 = 440U;  dur = 680U; }
            else if (c == 'u') { f0 = 122U; f1 = 340U;  dur = 640U; }
            else if (c == 'y') { f0 = 160U; f1 = 410U;  dur = 520U; }
            else if (c == 's' || c == 'f' || c == 'h' || c == 'z' || c == 'x' || c == 'c') {
                fricative = TRUE; dur = 360U;
            } else {
                f0 = 120U + (ULONG)((c % 7) * 14U);
                f1 = 380U + (ULONG)((c % 5) * 90U);
                dur = 340U;
            }
            f0 = (f0 * (ULONG)pitch_pct) / 100U;
            dur = (dur * 100U) / (ULONG)speed_pct;
            if (dur < 80U) dur = 80U;
            if (n + dur > max_samp) dur = max_samp - n;
            for (ULONG i = 0; i < dur; i++) {
                LONG env = 255;
                if (i < 48U) env = (LONG)(i * 255U / 48U);
                else if (i + 64U > dur) env = (LONG)((dur - i) * 255U / 64U);
                LONG s = 0;
                if (fricative) {
                    ULONG bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1U;
                    lfsr = (lfsr >> 1) | (bit << 15);
                    s = ((LONG)(lfsr & 0xFFU) - 128) / 2;
                } else {
                    phase1 += (f0 * 65536U) / rate;
                    phase2 += (f1 * 65536U) / rate;
                    LONG t1 = (LONG)((phase1 >> 8) & 0xFFU);
                    t1 = (t1 < 128) ? (t1 * 2 - 128) : (383 - t1 * 2);
                    LONG t2 = (LONG)((phase2 >> 8) & 0xFFU);
                    t2 = (t2 < 128) ? (t2 * 2 - 128) : (383 - t2 * 2);
                    s = (t1 * 3 + t2 * 2) / 6;
                }
                LONG val = 128 + (s * env) / 255;
                if (val < 0) val = 0;
                if (val > 255) val = 255;
                pcm[n++] = (UBYTE)val;
            }
        }
        dt_object_t synth;
        wb_memset(&synth, 0, sizeof(synth));
        synth.dt_GroupID = GID_SOUND;
        synth.pcm_samples = pcm;
        synth.pcm_len = n;
        synth.pcm_rate = rate;
        synth.pcm_bits = 8;
        dt_play_sound(&synth);
        wb_free(pcm);
    }
    return n;
}

typedef struct say_ui_st {
    struct Gadget *glist, *g_txt;
    int pitch, speed;
    char status[64];
} say_ui_st_t;

static void say_ui_close(struct Window *w) {
    say_ui_st_t *st = (say_ui_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void say_ui_draw(struct Window *w, struct RastPort *rp) {
    say_ui_st_t *st = (say_ui_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    char b[80]; wb_snprintf(b, sizeof(b), "Pitch: %d%%   Speed: %d%%", st->pitch, st->speed);
    gfx_draw_text_argb(rp, 14, 98, b, -1, 0xFF002255U, 0, FALSE);
    if (st->status[0]) gfx_draw_text_argb(rp, 14, 116, st->status, -1, 0xFF222222U, 0, FALSE);
}
static void say_ui_ev(struct Window *w, struct IntuiMessage *m) {
    say_ui_st_t *st = (say_ui_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { say_ui_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 2) { st->pitch = (int)g->gt_Value; intuition_redraw_window(w); }
        else if (g->GadgetID == 3) { st->speed = (int)g->gt_Value; intuition_redraw_window(w); }
        else if (g->GadgetID == 4) {
            struct StringInfo *si = st->g_txt ? (struct StringInfo *)st->g_txt->SpecialInfo : NULL;
            const char *ph = (si && si->Buffer && si->Buffer[0]) ? si->Buffer : "Amiga Workbench 3.2 ready";
            ULONG n = say_speak(ph, st->pitch, st->speed);
            wb_snprintf(st->status, sizeof(st->status), "Spoke %u samples -> HDA DMA.", (unsigned)n);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 5) say_ui_close(w);
    }
}

void wb_app_say(const char *text) {
    if (text && text[0]) {
        ULONG n = say_speak(text, 100, 100);
        char msg[240];
        wb_snprintf(msg, sizeof(msg), "[Say] Spoke %u samples (%u ms) -> Intel HDA: \"%s\"\n",
                    (unsigned)n, (unsigned)(n * 1000U / 11025U), text);
        kcon_puts(msg);
        return;
    }
    say_ui_st_t *st = (say_ui_st_t *)wb_zalloc(sizeof(say_ui_st_t));
    if (!st) return;
    st->pitch = 100; st->speed = 100;
    wb_strcpy(st->status, "Enter phrase and click Speak.");
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 76, 28, 280, 22, (STRPTR)"Text:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)"Amiga Workbench 3.2 ready" }, { GTST_MaxChars, 96 }, { TAG_DONE, 0 } };
    st->g_txt = g = CreateGadgetA(STRING_KIND, g, &n1, t1);
    struct NewGadget n2 = { 76, 56, 280, 18, (STRPTR)"Pitch:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTSL_Min, 60 }, { GTSL_Max, 180 }, { GTSL_Level, 100 }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n2, t2);
    struct NewGadget n3 = { 76, 80, 280, 18, (STRPTR)"Speed:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTSL_Min, 60 }, { GTSL_Max, 180 }, { GTSL_Level, 100 }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &n3, t3);
    struct NewGadget n4 = { 14, 152, 96, 22, (STRPTR)"Speak", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 260, 152, 96, 22, (STRPTR)"Close", NULL, 5, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 260 }, { WA_Top, 180 }, { WA_Width, 372 }, { WA_Height, 194 },
        { WA_Title, (IPTR)"Say - Speech Synthesizer" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = say_ui_draw; w->OnEvent = say_ui_ev; w->OnClose = say_ui_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

static const char *const g_fmt_fs[6] = { "PFS3", "FFS", "OFS", "FAT32", "EXT4", NULL };
typedef struct fmt_ui_st {
    struct Gadget *glist, *g_drv, *g_lbl;
    int fs_idx;
    BOOL quick;
    char msg[96];
} fmt_ui_st_t;
static void fmt_ui_close(struct Window *w) {
    fmt_ui_st_t *st = (fmt_ui_st_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) wb_free(st);
}
static void fmt_ui_draw(struct Window *w, struct RastPort *rp) {
    fmt_ui_st_t *st = (fmt_ui_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (!st) return;
    gfx_draw_text_argb(rp, 14, 124, st->msg, -1, 0xFF882222U, 0, FALSE);
}
static void fmt_ui_ev(struct Window *w, struct IntuiMessage *m) {
    fmt_ui_st_t *st = (fmt_ui_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { fmt_ui_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 3) st->fs_idx = (int)(g->gt_Value % 5U);
        else if (g->GadgetID == 4) st->quick = (g->gt_Value != 0);
        else if (g->GadgetID == 5) {
            struct StringInfo *ds = (struct StringInfo *)st->g_drv->SpecialInfo;
            struct StringInfo *ls = (struct StringInfo *)st->g_lbl->SpecialInfo;
            const char *drv = (ds && ds->Buffer && ds->Buffer[0]) ? ds->Buffer : "DH1:";
            const char *lbl = (ls && ls->Buffer && ls->Buffer[0]) ? ls->Buffer : "Work";
            if (wb_stricmp(drv, "DH0:") == 0 || wb_stricmp(drv, "DH0") == 0 || wb_stricmp(drv, "SYS:") == 0) {
                wb_strcpy(st->msg, "Refused: DH0:/SYS: is the active boot volume!");
                intuition_redraw_window(w);
                return;
            }
            char args[128];
            wb_snprintf(args, sizeof(args), "DRIVE %s NAME %s FS %s%s", drv, lbl, g_fmt_fs[st->fs_idx], st->quick ? " QUICK" : "");
            int rc = cmd_format(args);
            wb_snprintf(st->msg, sizeof(st->msg), rc == 0 ? "Formatted %s successfully." : "Format failed (rc=%d).", drv, rc);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 6) fmt_ui_close(w);
    }
}

void wb_app_format(void) {
    fmt_ui_st_t *st = (fmt_ui_st_t *)wb_zalloc(sizeof(fmt_ui_st_t));
    if (!st) return;
    st->quick = TRUE;
    wb_strcpy(st->msg, "DH0:/SYS: protected. Enter target volume to format.");
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 260, 22, (STRPTR)"Drive:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)"DH1:" }, { GTST_MaxChars, 31 }, { TAG_DONE, 0 } };
    st->g_drv = g = CreateGadgetA(STRING_KIND, g, &n1, t1);
    struct NewGadget n2 = { 84, 58, 260, 22, (STRPTR)"Label:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (IPTR)"Work" }, { GTST_MaxChars, 31 }, { TAG_DONE, 0 } };
    g = st->g_lbl = CreateGadgetA(STRING_KIND, g, &n2, t2);
    struct NewGadget n3 = { 84, 86, 150, 22, (STRPTR)"FS:", NULL, 3, 0, NULL, NULL };
    struct TagItem t3[] = { { GTCY_Labels, (IPTR)g_fmt_fs }, { GTCY_Active, 0 }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CYCLE_KIND, g, &n3, t3);
    struct NewGadget n4 = { 256, 86, 18, 18, (STRPTR)"Quick", NULL, 4, 0, NULL, NULL };
    struct TagItem t4[] = { { GTCB_Checked, 1 }, { TAG_DONE, 0 } };
    g = CreateGadgetA(CHECKBOX_KIND, g, &n4, t4);
    struct NewGadget n5 = { 14, 174, 100, 22, (STRPTR)"Format", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    struct NewGadget n6 = { 244, 174, 100, 22, (STRPTR)"Cancel", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n6, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 270 }, { WA_Top, 170 }, { WA_Width, 360 }, { WA_Height, 214 },
        { WA_Title, (IPTR)"Format - Multi-FS Disk Formatter" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = fmt_ui_draw; w->OnEvent = fmt_ui_ev; w->OnClose = fmt_ui_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== DiskCopy ==================== */
typedef struct dc_st { struct Gadget *glist, *g_src, *g_dst; char msg[80]; } dc_st_t;
static void dc_close(struct Window *w) {
    dc_st_t *st = (dc_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void dc_draw(struct Window *w, struct RastPort *rp) {
    dc_st_t *st = (dc_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (st && st->msg[0]) gfx_draw_text_argb(rp, 14, 86, st->msg, -1, 0xFF002255U, 0, FALSE);
}
static void dc_ev(struct Window *w, struct IntuiMessage *m) {
    dc_st_t *st = (dc_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { dc_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 3) {
            const char *src = ((struct StringInfo *)st->g_src->SpecialInfo)->Buffer;
            const char *dst = ((struct StringInfo *)st->g_dst->SpecialInfo)->Buffer;
            char cmd[192]; wb_snprintf(cmd, sizeof(cmd), "DiskCopy FROM %s TO %s", src, dst);
            int rc = dos_run_command_line(cmd);
            wb_snprintf(st->msg, sizeof(st->msg), rc == 0 ? "DiskCopy complete." : "DiskCopy failed (rc=%d).", rc);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 4) dc_close(w);
    }
}
void wb_app_diskcopy(void) {
    dc_st_t *st = (dc_st_t *)wb_zalloc(sizeof(dc_st_t));
    if (!st) return;
    wb_strcpy(st->msg, "Select source and destination drives or dirs.");
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 76, 30, 260, 22, (STRPTR)"From:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)"RAM:src" }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    st->g_src = g = CreateGadgetA(STRING_KIND, g, &n1, t1);
    struct NewGadget n2 = { 76, 58, 260, 22, (STRPTR)"To:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (IPTR)"RAM:dst" }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    st->g_dst = g = CreateGadgetA(STRING_KIND, g, &n2, t2);
    struct NewGadget n3 = { 14, 126, 96, 22, (STRPTR)"Copy", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 240, 126, 96, 22, (STRPTR)"Cancel", NULL, 4, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 280 }, { WA_Top, 190 }, { WA_Width, 352 }, { WA_Height, 168 },
        { WA_Title, (IPTR)"DiskCopy" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = dc_draw; w->OnEvent = dc_ev; w->OnClose = dc_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

/* ==================== Find (Recursive File Search) ==================== */
typedef struct find_st {
    struct Gadget *glist, *g_dir, *g_pat;
    char hits[12][96];
    int  hit_cnt;
} find_st_t;

static void find_walk(find_st_t *st, const char *dir, const char *pat, int depth) {
    if (depth > 4 || st->hit_cnt >= 12) return;
    fs_dirent_t *ents = (fs_dirent_t *)wb_zalloc(sizeof(fs_dirent_t) * 64U);
    if (!ents) return;
    int n = vfs_readdir(dir, ents, 64);
    size_t dl = wb_strlen(dir);
    for (int i = 0; i < n && st->hit_cnt < 12; i++) {
        if (wb_strcmp(ents[i].name, ".") == 0 || wb_strcmp(ents[i].name, "..") == 0) continue;
        char fp[160];
        if (dl > 0 && (dir[dl - 1] == ':' || dir[dl - 1] == '/')) wb_snprintf(fp, sizeof(fp), "%s%s", dir, ents[i].name);
        else wb_snprintf(fp, sizeof(fp), "%s/%s", dir, ents[i].name);
        if (!pat[0] || wb_strstr(ents[i].name, pat)) {
            wb_strncpy(st->hits[st->hit_cnt++], fp, 95);
        }
        if (ents[i].is_dir && depth < 4) find_walk(st, fp, pat, depth + 1);
    }
    wb_free(ents);
}
static void find_close(struct Window *w) {
    find_st_t *st = (find_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void find_draw(struct Window *w, struct RastPort *rp) {
    find_st_t *st = (find_st_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFBBBBBCU);
    gfx_fill_rect_argb(rp, 10, 62, iw - 20, ih - 72, 0xFFFFFFFFU);
    gfx_draw_bevel(rp, 10, 62, iw - 20, ih - 72, TRUE, 0xFFFFFFFFU, 0xFF444444U);
    if (!st) return;
    if (st->hit_cnt == 0) gfx_draw_text_argb(rp, 18, 80, "No matches yet. Click Search.", -1, 0xFF666666U, 0, FALSE);
    for (int i = 0; i < st->hit_cnt; i++) {
        gfx_draw_text_argb(rp, 16, 78 + i * 14, st->hits[i], -1, 0xFF002255U, 0, FALSE);
    }
}
static void find_ev(struct Window *w, struct IntuiMessage *m) {
    find_st_t *st = (find_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { find_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (g && g->GadgetID == 3) {
            const char *dir = ((struct StringInfo *)st->g_dir->SpecialInfo)->Buffer;
            const char *pat = ((struct StringInfo *)st->g_pat->SpecialInfo)->Buffer;
            st->hit_cnt = 0;
            find_walk(st, (dir && dir[0]) ? dir : "SYS:", pat ? pat : "", 0);
            intuition_redraw_window(w);
        }
    }
}
void wb_app_find(void) {
    find_st_t *st = (find_st_t *)wb_zalloc(sizeof(find_st_t));
    if (!st) return;
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 56, 28, 170, 22, (STRPTR)"In:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)"SYS:Devs/Monitors" }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    st->g_dir = g = CreateGadgetA(STRING_KIND, g, &n1, t1);
    struct NewGadget n2 = { 268, 28, 110, 22, (STRPTR)"Name:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (IPTR)"" }, { GTST_MaxChars, 31 }, { TAG_DONE, 0 } };
    st->g_pat = g = CreateGadgetA(STRING_KIND, g, &n2, t2);
    struct NewGadget n3 = { 386, 28, 72, 22, (STRPTR)"Search", NULL, 3, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 200 }, { WA_Top, 130 }, { WA_Width, 472 }, { WA_Height, 274 },
        { WA_Title, (IPTR)"Find" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = find_draw; w->OnEvent = find_ev; w->OnClose = find_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

void wb_app_help(const char *topic) {
    wb_app_amigaguide((topic && topic[0] && wb_file_exists(topic)) ? topic : "SYS:Samples/welcome.guide");
}

static BOOL g_nofast_active = FALSE;
void wb_app_nofastmem(void) {
    g_nofast_active = !g_nofast_active;
    char msg[160];
    wb_snprintf(msg, sizeof(msg), "NoFastMem mode: %s\nExec Pool free: %u KiB / %u KiB\nPOSIX RAM free: %u MiB",
                g_nofast_active ? "ACTIVE (legacy Chip-RAM hint)" : "OFF (all memory available)",
                (unsigned)(exec_avail_mem(MEMF_ANY) / 1024U), (unsigned)(exec_avail_mem(MEMF_TOTAL) / 1024U),
                (unsigned)((mmu68_free_frames() * 4096U) / (1024U * 1024U)));
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"NoFastMem", (STRPTR)msg, (STRPTR)"OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

/* ==================== UnArc & Installer ==================== */
typedef struct arc_st { struct Gadget *glist, *g_arc, *g_dst; char msg[96]; } arc_st_t;
static void arc_close(struct Window *w) {
    arc_st_t *st = (arc_st_t *)w->UserData; struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL; CloseWindow(w); if (gl) FreeGadgets(gl); if (st) wb_free(st);
}
static void arc_draw(struct Window *w, struct RastPort *rp) {
    arc_st_t *st = (arc_st_t *)w->UserData;
    gfx_fill_rect_argb(rp, 0, 0, w->Width, w->Height, 0xFFBBBBBCU);
    if (st) gfx_draw_text_argb(rp, 14, 90, st->msg, -1, 0xFF002255U, 0, FALSE);
}
static void arc_ev(struct Window *w, struct IntuiMessage *m) {
    arc_st_t *st = (arc_st_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { arc_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        const char *ap = ((struct StringInfo *)st->g_arc->SpecialInfo)->Buffer;
        const char *dp = ((struct StringInfo *)st->g_dst->SpecialInfo)->Buffer;
        if (g->GadgetID == 3 || g->GadgetID == 4) {
            char cmd[192];
            if (wb_strstr(ap, ".lha") || wb_strstr(ap, ".LHA"))
                wb_snprintf(cmd, sizeof(cmd), "LHA %c %s %s", g->GadgetID == 3 ? 'x' : 'l', ap, dp);
            else
                wb_snprintf(cmd, sizeof(cmd), "tar %s %s", g->GadgetID == 3 ? "-xf" : "-tf", ap);
            int rc = dos_run_command_line(cmd);
            wb_snprintf(st->msg, sizeof(st->msg), rc == 0 ? "Archive operation complete." : "Archive cmd returned rc=%d.", rc);
            intuition_redraw_window(w);
        } else if (g->GadgetID == 5) arc_close(w);
    }
}
void wb_app_unarc(const char *path) {
    arc_st_t *st = (arc_st_t *)wb_zalloc(sizeof(arc_st_t));
    if (!st) return;
    wb_strcpy(st->msg, "Supports .lha, .tar, .zip via Shell tools.");
    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget n1 = { 84, 30, 270, 22, (STRPTR)"Archive:", NULL, 1, 0, NULL, NULL };
    struct TagItem t1[] = { { GTST_String, (IPTR)(path && path[0] ? path : "RAM:archive.lha") }, { GTST_MaxChars, 95 }, { TAG_DONE, 0 } };
    st->g_arc = g = CreateGadgetA(STRING_KIND, g, &n1, t1);
    struct NewGadget n2 = { 84, 58, 270, 22, (STRPTR)"Dest:", NULL, 2, 0, NULL, NULL };
    struct TagItem t2[] = { { GTST_String, (IPTR)"RAM:" }, { GTST_MaxChars, 63 }, { TAG_DONE, 0 } };
    st->g_dst = g = CreateGadgetA(STRING_KIND, g, &n2, t2);
    struct NewGadget n3 = { 14, 130, 96, 22, (STRPTR)"Extract", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n3, NULL);
    struct NewGadget n4 = { 134, 130, 96, 22, (STRPTR)"List", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &n4, NULL);
    struct NewGadget n5 = { 258, 130, 96, 22, (STRPTR)"Close", NULL, 5, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &n5, NULL);
    st->glist = glist;
    struct TagItem wt[] = {
        { WA_Left, 260 }, { WA_Top, 175 }, { WA_Width, 370 }, { WA_Height, 172 },
        { WA_Title, (IPTR)"UnArc - Archive Extractor" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (IPTR)glist }, { WA_UserData, (IPTR)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = arc_draw; w->OnEvent = arc_ev; w->OnClose = arc_close; }
    else { FreeGadgets(glist); wb_free(st); }
    intuition_redraw_all();
}

void wb_app_installer(const char *script) {
    char chosen[160] = "";
    if (script && script[0]) wb_strncpy(chosen, script, 159);
    else {
        struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, NULL);
        if (fr) {
            wb_strcpy(fr->fr_Title, "Select Installer Script");
            if (AslRequest(fr, NULL) && fr->fr_File[0])
                wb_snprintf(chosen, sizeof(chosen), "%s/%s", fr->fr_Drawer, fr->fr_File);
            FreeAslRequest(fr);
        }
    }
    if (!chosen[0]) {
        struct EasyStruct es = { sizeof(es), 0, (STRPTR)"Installer", (STRPTR)"Amiga Installer v44 ready.\nSelect a script or pass a script path to install.", (STRPTR)"OK" };
        EasyRequestArgs(NULL, &es, NULL, NULL);
        return;
    }
    char cmd[192]; wb_snprintf(cmd, sizeof(cmd), "Execute %s", chosen);
    int rc = dos_run_command_line(cmd);
    char msg[192]; wb_snprintf(msg, sizeof(msg), "Executed '%s' (rc=%d).", chosen, rc);
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"Installer", (STRPTR)msg, (STRPTR)"OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

static void hdtb_draw(struct Window *w, struct RastPort *rp) {
    (void)w;
    LONG y = 20;
    gfx_draw_text_argb(rp, 10, y, "HDToolBox - Discovered Block Devices (NVMe/AHCI/USB):", -1, 0xFF003388U, 0, FALSE); y += 20;
    for (int i = 0; i < k68_blk_count(); i++) {
        k68_disk_t *dk = k68_blk_get(i);
        char line[96];
        wb_snprintf(line, sizeof(line), "%s  (%llu MiB)  %s", dk->name,
                    (unsigned long long)((dk->total_sectors * dk->sector_size) / (1024ULL * 1024ULL)), dk->model);
        gfx_draw_text_argb(rp, 14, y, line, -1, 0xFF000000U, 0, FALSE); y += 16;
    }
    y += 10;
    gfx_draw_text_argb(rp, 10, y, "Mounted AmigaDOS Volumes:", -1, 0xFF003388U, 0, FALSE); y += 20;
    for (int i = 0; i < vfs_mount_count(); i++) {
        k68_mount_t *mt = vfs_get_mount(i);
        char line[96];
        wb_snprintf(line, sizeof(line), "%s: -> %s [%s] '%s'", mt->dev_name, mt->mount_path, mt->mnt->drv->name, mt->mnt->label);
        gfx_draw_text_argb(rp, 14, y, line, -1, 0xFF000000U, 0, FALSE); y += 16;
    }
}
void wb_app_hdtoolbox(void) {
    struct TagItem wt[] = {
        { WA_Left, 220 }, { WA_Top, 160 }, { WA_Width, 460 }, { WA_Height, 220 },
        { WA_Title, (ULONG)(uintptr_t)"HDToolBox" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ICONIFY | WFLG_SIZEGADGET | WFLG_ACTIVATE },
        { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) w->OnRedraw = hdtb_draw;
    intuition_redraw_all();
}

void wb_app_fixfonts(void) {
    df_fix_stats_t fst;
    diskfont_fix_fonts_stats("SYS:Fonts", &fst);
    char msg[192];
    wb_snprintf(msg, sizeof(msg),
        "Reindexed SYS:Fonts/:\n%d bitmap .font file(s)\n%d outline .otag file(s) (%d new)\n%d total font(s) indexed.",
        fst.bitmap_fonts, fst.otags_total, fst.otags_created, fst.total_fonts);
    struct EasyStruct es = { sizeof(es), 0, "FixFonts", msg, "OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

/* ==================== Intellifont (Outline Font Manager & Bitmap Baker) ==================== */
typedef struct if_state {
    struct AvailFontsHeader *afh;
    int map[64];
    const char *names[64];
    int n_out;
    int sel;
    UWORD sz;
    struct GlyphEngine *ge;
    struct TextFont *hdr_tf;
    struct Gadget *glist;
    struct Gadget *g_list;
    char status[96];
} if_state_t;

static void if_scan(if_state_t *st) {
    if (st->afh) { wb_free(st->afh); st->afh = NULL; }
    st->n_out = 0;
    LONG cap = (LONG)(sizeof(struct AvailFontsHeader) + 96 * sizeof(struct AvailFonts));
    st->afh = (struct AvailFontsHeader *)wb_zalloc((size_t)cap);
    if (!st->afh) return;
    LONG def = AvailFonts(st->afh, cap, AFF_DISK);
    if (def > 0) {
        LONG ncap = cap + def + (LONG)sizeof(struct AvailFonts);
        struct AvailFontsHeader *big = (struct AvailFontsHeader *)wb_zalloc((size_t)ncap);
        if (big) { wb_free(st->afh); st->afh = big; (void)AvailFonts(st->afh, ncap, AFF_DISK); }
    }
    int nf = (int)st->afh->afh_NumEntries;
    for (int i = 0; i < nf && st->n_out < 63; i++) {
        UBYTE k = st->afh->afh_Entries[i].af_FontKind;
        if (k == FONTKIND_INTELLIFONT || k == FONTKIND_TRUETYPE || k == FONTKIND_OPENTYPE) {
            const char *nm = st->afh->afh_Entries[i].af_Name;
            BOOL dup = FALSE;
            for (int j = 0; j < st->n_out; j++) {
                if (wb_stricmp(st->names[j], nm) == 0) { dup = TRUE; break; }
            }
            if (dup) continue;
            int ins = st->n_out;
            while (ins > 0 && wb_stricmp(st->names[ins - 1], nm) > 0) {
                st->names[ins] = st->names[ins - 1];
                st->map[ins] = st->map[ins - 1];
                ins--;
            }
            st->map[ins] = i;
            st->names[ins] = nm;
            st->n_out++;
        }
    }
    st->names[st->n_out] = NULL;
    if (st->sel >= st->n_out) st->sel = 0;
}

static char *if_last_dot(char *s) {
    char *last = NULL;
    while (s && *s) { if (*s == '.') last = s; s++; }
    return last;
}

static void if_draw_bullet_preview(if_state_t *st, struct RastPort *rp, LONG x0, LONG y0, LONG w, LONG h) {
    gfx_fill_rect_argb(rp, x0, y0, w, h, 0xFFFFFFFFU);
    gfx_draw_bevel(rp, x0, y0, w, h, TRUE, 0xFFFFFFFFU, 0xFF444444U);
    if (!st->ge || !st->afh || st->n_out == 0) return;
    struct AvailFonts *af = &st->afh->afh_Entries[st->map[st->sel]];
    char otag[128];
    if (wb_strstr(af->af_Name, ".otag") || wb_strstr(af->af_Name, ".OTAG"))
        wb_snprintf(otag, sizeof(otag), "SYS:Fonts/%s", af->af_Name);
    else {
        char stem[64]; wb_strncpy(stem, af->af_Name, 63); stem[63] = 0;
        char *dot = if_last_dot(stem); if (dot) *dot = 0;
        wb_snprintf(otag, sizeof(otag), "SYS:Fonts/%s.otag", stem);
    }
    LONG xdpi = GetDiskFontCtrl(DFCTRL_XDPI); if (xdpi <= 0) xdpi = 72;
    LONG ydpi = GetDiskFontCtrl(DFCTRL_YDPI); if (ydpi <= 0) ydpi = 72;
    struct TagItem set_tags[] = {
        { OT_OTagPath,   (ULONG)(uintptr_t)otag },
        { OT_DeviceDPI,  (((ULONG)xdpi << 16) | (ULONG)(ydpi & 0xFFFFU)) },
        { OT_PointHeight,(ULONG)((ULONG)st->sz << 16) },
        { TAG_DONE, 0 }
    };
    if (SetInfoA(st->ge, set_tags) != 0) {
        if (st->hdr_tf) SetFont(rp, st->hdr_tf);
        gfx_draw_text_argb(rp, x0 + 8, y0 + 24, "bullet.library: no .otag for font", -1, 0xFF883333U, 0, FALSE);
        return;
    }
    const char *sample = "Amiga Bullet 0123 AV To";
    LONG pen_x = x0 + 10;
    LONG base_y = y0 + h - 18;
    ULONG prev_cp = 0;
    for (int i = 0; sample[i] && pen_x < x0 + w - 12; i++) {
        ULONG cp = (UBYTE)sample[i];
        struct TagItem ctag[] = { { OT_GlyphCode, cp }, { TAG_DONE, 0 } };
        SetInfoA(st->ge, ctag);
        if (prev_cp) {
            LONG kp = 0;
            struct TagItem kpair[] = { { OT_GlyphCode, prev_cp }, { OT_GlyphCode2, cp }, { OT_TextKernPair, (ULONG)(uintptr_t)&kp }, { TAG_DONE, 0 } };
            ObtainInfoA(st->ge, kpair);
            pen_x += (kp >> 16);
        }
        struct GlyphMap *gm = NULL;
        struct TagItem otag_gm[] = { { OT_GlyphMap8Bit, (ULONG)(uintptr_t)&gm }, { TAG_DONE, 0 } };
        if (ObtainInfoA(st->ge, otag_gm) == 0 && gm) {
            if (gm->glm_BitMap && gm->glm_BlackWidth > 0 && gm->glm_BlackHeight > 0 && rp->BitMap && rp->BitMap->bm_ARGB) {
                LONG bx0 = rp->OriginX + x0 + 2;
                LONG by0 = rp->OriginY + y0 + 2;
                LONG bx1 = rp->OriginX + x0 + w - 3;
                LONG by1 = rp->OriginY + y0 + h - 3;
                LONG gx0 = pen_x + (LONG)gm->glm_X0 + rp->OriginX;
                LONG gy0 = base_y - (LONG)gm->glm_Y0 + rp->OriginY;
                for (UWORD r = 0; r < gm->glm_BlackHeight; r++) {
                    LONG dy = gy0 + r;
                    if (dy < 0 || dy >= (LONG)rp->BitMap->bm_Height) continue;
                    if (dy < by0 || dy > by1) continue;
                    ULONG *drow = rp->BitMap->bm_ARGB + (ULONG)dy * rp->BitMap->bm_Stride;
                    const UBYTE *srow = gm->glm_BitMap + (ULONG)r * gm->glm_BMModulo;
                    for (UWORD c = 0; c < gm->glm_BlackWidth; c++) {
                        UBYTE a = srow[c];
                        if (!a) continue;
                        LONG dx = gx0 + c;
                        if (dx < 0 || dx >= (LONG)rp->BitMap->bm_Width) continue;
                        if (dx < bx0 || dx > bx1) continue;
                        if (rp->Layer && !Layer_PointVisible(rp->Layer, dx, dy)) continue;
                        ULONG bg = drow[dx];
                        ULONG inv = 255U - a;
                        ULONG rb = (((bg >> 16) & 0xFFU) * inv) / 255U;
                        ULONG gb = (((bg >> 8)  & 0xFFU) * inv) / 255U;
                        ULONG bb = ((bg & 0xFFU) * inv) / 255U;
                        drow[dx] = 0xFF000000U | (rb << 16) | (gb << 8) | bb;
                    }
                }
            }
            pen_x += (LONG)(gm->glm_Width >> 16);
            struct TagItem rtag[] = { { OT_GlyphMap8Bit, (ULONG)(uintptr_t)gm }, { TAG_DONE, 0 } };
            ReleaseInfoA(st->ge, rtag);
        } else {
            pen_x += (LONG)st->sz / 2;
        }
        prev_cp = cp;
    }
}

static void if_bake_bitmap(if_state_t *st) {
    if (!st->afh || st->n_out == 0) return;
    struct AvailFonts *af = &st->afh->afh_Entries[st->map[st->sel]];
    char stem[48]; wb_strncpy(stem, af->af_Name, 47); stem[47] = 0;
    char *dot = if_last_dot(stem); if (dot) *dot = 0;
    struct TextAttr ta = { af->af_Name, st->sz, 0, 0 };
    struct TextFont *tf = OpenDiskFont(&ta);
    if (!tf || !tf->tf_RenderGlyph) { wb_strcpy(st->status, "Bake failed: OpenDiskFont error."); return; }

    UWORD ys = st->sz;
    UWORD lo = 32, hi = 126, nch = hi - lo + 1;
    UWORD bl = tf->tf_Baseline ? tf->tf_Baseline : (UWORD)(ys * 3 / 4);
    ULONG total_bits = 0;
    UWORD widths[95], advs[95];
    ULONG boffs[95];
    const wb_glyph_t *gl;
    for (UWORD i = 0; i < nch; i++) {
        gl = tf->tf_RenderGlyph(tf, lo + i, 0);
        UWORD gw = (gl && gl->width > 0) ? gl->width : 1;
        UWORD ad = (gl && gl->advance_x > 0) ? (UWORD)gl->advance_x : (UWORD)(ys / 2);
        boffs[i] = total_bits; widths[i] = gw; advs[i] = ad; total_bits += gw;
    }
    UWORD modulo = (UWORD)(((total_bits + 15U) / 16U) * 2U);
    ULONG cd_sz = (ULONG)modulo * ys;
    ULONG cl_sz = (ULONG)nch * 4U;
    ULONG cs_sz = (ULONG)nch * 2U;
    ULONG ck_sz = (ULONG)nch * 2U;
    ULONG total_sz = 32U + cd_sz + cl_sz + cs_sz + ck_sz;
    UBYTE *buf = (UBYTE *)wb_zalloc(total_sz);
    if (!buf) { CloseFont(tf); wb_strcpy(st->status, "Bake failed: out of memory."); return; }
    ULONG cd_off = 32U, cl_off = cd_off + cd_sz, cs_off = cl_off + cl_sz, ck_off = cs_off + cs_sz;
    wb_memcpy(buf, "AMBF", 4);
    wb_wbe16(buf + 4, ys); wb_wbe16(buf + 6, tf->tf_XSize ? tf->tf_XSize : (UWORD)(ys / 2));
    wb_wbe16(buf + 8, bl); buf[10] = (UBYTE)lo; buf[11] = (UBYTE)hi;
    wb_wbe16(buf + 12, modulo); wb_wbe16(buf + 14, (UWORD)tf->tf_Flags);
    wb_wbe32(buf + 16, cd_off); wb_wbe32(buf + 20, cl_off);
    wb_wbe32(buf + 24, cs_off); wb_wbe32(buf + 28, ck_off);
    for (UWORD i = 0; i < nch; i++) {
        gl = tf->tf_RenderGlyph(tf, lo + i, 0);
        if (gl && gl->alpha && gl->width > 0 && gl->height > 0) {
            LONG gy0 = (LONG)bl - (LONG)gl->top;
            for (UWORD r = 0; r < gl->height; r++) {
                LONG dy = gy0 + r;
                if (dy < 0 || dy >= (LONG)ys) continue;
                for (UWORD c = 0; c < gl->width; c++) {
                    if (gl->alpha[r * gl->width + c] >= 110) {
                        ULONG bx = boffs[i] + c;
                        buf[cd_off + (ULONG)dy * modulo + (bx >> 3)] |= (UBYTE)(0x80U >> (bx & 7U));
                    }
                }
            }
        }
        wb_wbe16(buf + cl_off + i * 4U, (UWORD)boffs[i]);
        wb_wbe16(buf + cl_off + i * 4U + 2U, widths[i]);
        wb_wbe16(buf + cs_off + i * 2U, advs[i]);
    }
    CloseFont(tf);
    char dirp[128], pathp[160];
    wb_snprintf(dirp, sizeof(dirp), "SYS:Fonts/%s", stem);
#ifdef PFS3_FREESTANDING
    fs_stat_t fst;
    if (vfs_stat(dirp, &fst) != 0) (void)vfs_mkdir(dirp);
#endif
    wb_snprintf(pathp, sizeof(pathp), "%s/%u", dirp, (unsigned)ys);
    int rc = wb_file_write_all(pathp, buf, total_sz);
    wb_free(buf);
    if (rc == 0) {
        diskfont_fix_fonts("SYS:Fonts");
        if_scan(st);
        wb_snprintf(st->status, sizeof(st->status), "Baked %s/%u (AMBF, %u B) & indexed.", stem, (unsigned)ys, (unsigned)total_sz);
    } else {
        wb_snprintf(st->status, sizeof(st->status), "Bake write failed: %s", pathp);
    }
}

static void if_install_font(if_state_t *st) {
    struct FileRequester *fr = (struct FileRequester *)AllocAslRequest(ASL_FileRequest, NULL);
    if (!fr) return;
    wb_strcpy(fr->fr_Title, "Install Outline Font (.ttf/.otf/.woff/.type)");
    wb_strcpy(fr->fr_Drawer, "SYS:Fonts");
    if (AslRequest(fr, NULL) && fr->fr_File[0]) {
        char src[256];
        size_t dl = wb_strlen(fr->fr_Drawer);
        if (dl && (fr->fr_Drawer[dl - 1] == ':' || fr->fr_Drawer[dl - 1] == '/'))
            wb_snprintf(src, sizeof(src), "%s%s", fr->fr_Drawer, fr->fr_File);
        else
            wb_snprintf(src, sizeof(src), "%s/%s", fr->fr_Drawer, fr->fr_File);
        UBYTE *data = NULL; ULONG len = 0;
        if (wb_file_read_all(src, &data, &len) == 0 && len > 16) {
            const char *sub = "_TrueType";
            if (wb_strstr(fr->fr_File, ".otf") || wb_strstr(fr->fr_File, ".OTF") ||
                wb_strstr(fr->fr_File, ".woff") || wb_strstr(fr->fr_File, ".WOFF")) sub = "_OpenType";
            else if (wb_strstr(fr->fr_File, ".type") || wb_strstr(fr->fr_File, ".TYPE")) sub = "_Bullet";
            char dst[256];
            wb_snprintf(dst, sizeof(dst), "SYS:Fonts/%s/%s", sub, fr->fr_File);
            if (wb_file_write_all(dst, data, len) == 0) {
                diskfont_fix_fonts("SYS:Fonts");
                if_scan(st);
                wb_snprintf(st->status, sizeof(st->status), "Installed %s -> %s", fr->fr_File, sub);
            } else wb_strcpy(st->status, "Install failed: write error.");
            wb_free(data);
        } else {
            if (data) wb_free(data);
            wb_strcpy(st->status, "Install failed: cannot read file.");
        }
    }
    FreeAslRequest(fr);
}

static void if_draw(struct Window *w, struct RastPort *rp) {
    if_state_t *st = (if_state_t *)w->UserData;
    LONG iw = w->Width - w->BorderLeft - w->BorderRight;
    LONG ih = w->Height - w->BorderTop - w->BorderBottom;
    gfx_fill_rect_argb(rp, 0, 0, iw, ih, 0xFFDDDDDDU);
    if (!st) return;
    if (st->hdr_tf) SetFont(rp, st->hdr_tf);
    char hdr[96];
    LONG xdpi = GetDiskFontCtrl(DFCTRL_XDPI); if (xdpi <= 0) xdpi = 72;
    LONG ydpi = GetDiskFontCtrl(DFCTRL_YDPI); if (ydpi <= 0) ydpi = 72;
    wb_snprintf(hdr, sizeof(hdr), "Outline Fonts (%d)  DPI: %ldx%ld  Size: %upt",
                st->n_out, (long)xdpi, (long)ydpi, (unsigned)st->sz);
    gfx_draw_text_argb(rp, 10, 14, hdr, -1, 0xFF003388U, 0, FALSE);
    if_draw_bullet_preview(st, rp, 206, 24, iw - 216, 84);
    if (st->hdr_tf) SetFont(rp, st->hdr_tf);
    gfx_draw_text_argb(rp, 10, ih - 12, st->status, -1, 0xFF222222U, 0, FALSE);
}

static void if_close(struct Window *w) {
    if_state_t *st = (if_state_t *)w->UserData;
    struct Gadget *gl = st ? st->glist : NULL;
    w->UserData = NULL;
    CloseWindow(w);
    if (gl) FreeGadgets(gl);
    if (st) {
        if (st->ge) CloseEngine(st->ge);
        if (st->hdr_tf) CloseFont(st->hdr_tf);
        if (st->afh) wb_free(st->afh);
        wb_free(st);
    }
}

static void if_event(struct Window *w, struct IntuiMessage *m) {
    if_state_t *st = (if_state_t *)w->UserData;
    if (!st) return;
    if (m->Class == IDCMP_CLOSEWINDOW) { if_close(w); return; }
    if (m->Class == IDCMP_GADGETUP) {
        struct Gadget *g = (struct Gadget *)m->IAddress;
        if (!g) return;
        if (g->GadgetID == 1) { st->sel = (int)g->gt_Value; intuition_redraw_window(w); }
        else if (g->GadgetID == 2) { st->sz = (UWORD)g->gt_Value; intuition_redraw_window(w); }
        else if (g->GadgetID == 3) {
            if_install_font(st);
            if (st->g_list) {
                struct TagItem lt[] = { { GTLV_Labels, (ULONG)(uintptr_t)st->names }, { GTLV_Selected, (ULONG)st->sel }, { TAG_DONE, 0 } };
                GT_SetGadgetAttrsA(st->g_list, w, NULL, lt);
            }
            intuition_redraw_window(w);
        } else if (g->GadgetID == 4) {
            if_bake_bitmap(st);
            if (st->g_list) {
                struct TagItem lt[] = { { GTLV_Labels, (ULONG)(uintptr_t)st->names }, { GTLV_Selected, (ULONG)st->sel }, { TAG_DONE, 0 } };
                GT_SetGadgetAttrsA(st->g_list, w, NULL, lt);
            }
            intuition_redraw_window(w);
        } else if (g->GadgetID == 5) { wb_app_fixfonts(); if_scan(st); intuition_redraw_window(w); }
        else if (g->GadgetID == 6) { if_close(w); }
    }
}

void wb_app_intellifont(void) {
    if_state_t *st = (if_state_t *)wb_zalloc(sizeof(if_state_t));
    if (!st) return;
    st->sz = 20;
    st->hdr_tf = font_builtin_topaz(8);
    st->ge = OpenEngine();
    wb_strcpy(st->status, "Ready - bullet.library outline engine active.");
    if_scan(st);

    struct Gadget *glist = NULL, *g = CreateContext(&glist);
    struct NewGadget ngl = { 12, 44, 188, 156, NULL, NULL, 1, 0, NULL, NULL };
    struct TagItem lt[] = { { GTLV_Labels, (ULONG)(uintptr_t)st->names }, { GTLV_Selected, 0 }, { TAG_DONE, 0 } };
    g = st->g_list = CreateGadgetA(LISTVIEW_KIND, g, &ngl, lt);
    struct NewGadget ngs = { 272, 136, 226, 18, (STRPTR)"Size", NULL, 2, 0, NULL, NULL };
    struct TagItem slt[] = { { GTSL_Min, 8 }, { GTSL_Max, 48 }, { GTSL_Level, st->sz }, { TAG_DONE, 0 } };
    g = CreateGadgetA(SLIDER_KIND, g, &ngs, slt);
    struct NewGadget ngi = { 210, 164, 92, 24, (STRPTR)"Install...", NULL, 3, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngi, NULL);
    struct NewGadget ngb = { 310, 164, 102, 24, (STRPTR)"Bake Bitmap", NULL, 4, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngb, NULL);
    struct NewGadget ngf = { 420, 164, 82, 24, (STRPTR)"FixFonts", NULL, 5, 0, NULL, NULL };
    g = CreateGadgetA(BUTTON_KIND, g, &ngf, NULL);
    struct NewGadget ngc = { 420, 194, 82, 22, (STRPTR)"Close", NULL, 6, 0, NULL, NULL };
    CreateGadgetA(BUTTON_KIND, g, &ngc, NULL);
    st->glist = glist;

    struct TagItem wt[] = {
        { WA_Left, 180 }, { WA_Top, 170 }, { WA_Width, 520 }, { WA_Height, 248 },
        { WA_Title, (ULONG)(uintptr_t)"Intellifont - Outline Font Manager (bullet.library)" },
        { WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET | WFLG_ACTIVATE },
        { WA_Gadgets, (ULONG)(uintptr_t)glist }, { WA_UserData, (ULONG)(uintptr_t)st }, { TAG_DONE, 0 }
    };
    struct Window *w = OpenWindowTagList(NULL, wt);
    if (w) { w->OnRedraw = if_draw; w->OnEvent = if_event; w->OnClose = if_close; }
    else {
        FreeGadgets(glist);
        if (st->ge) CloseEngine(st->ge);
        if (st->hdr_tf) CloseFont(st->hdr_tf);
        if (st->afh) wb_free(st->afh);
        wb_free(st);
    }
    intuition_redraw_all();
}
