#include "wb_port.h"
#include "k68_kernel.h"
#include "workbench_apps.h"
#include "datatypes/datatypes.h"
#include "libraries/amigaguide.h"
#include "libraries/asl.h"
#include "libraries/gadtools.h"
#include "libraries/diskfont.h"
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

/* ==================== Say / Format / HDToolBox / FixFonts / Intellifont ==================== */
void wb_app_say(const char *text) {
    BOOL has_arg = (text && text[0]);
    const char *phrase = has_arg ? text : "Amiga Workbench 3.2 ready";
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
                ULONG sil = (c == ' ') ? 360U : 600U;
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
    if (has_arg) {
        char msg[240];
        wb_snprintf(msg, sizeof(msg), "[Say] Spoke %u samples (%u ms) -> Intel HDA: \"%s\"\n",
                    (unsigned)n, (unsigned)(n * 1000U / rate), phrase);
        kcon_puts(msg);
    } else {
        struct EasyStruct es = { sizeof(es), 0, "Say (Speech Synthesizer)",
            (STRPTR)"AmigaOS 68060 formant speech played over Intel HDA DMA.", (STRPTR)"OK" };
        EasyRequestArgs(NULL, &es, NULL, NULL);
    }
}

void wb_app_format(void) {
    struct EasyStruct es = { sizeof(es), 0, "Format",
        "Multi-FS Disk Formatter ready!\n"
        "Supported: PFS3, OFS/FFS, FAT12/16/32, exFAT, ext2/3/4, NTFS, HFS+\n"
        "Run 'Format DRIVE <name> FS <type>' in AmigaShell.", "OK" };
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
    diskfont_fix_fonts("SYS:Fonts");
    struct EasyStruct es = { sizeof(es), 0, "FixFonts",
        "Reindexed SYS:Fonts/ (Bitmap .font, Intellifont .otag, TrueType .ttf, OpenType .otf).", "OK" };
    EasyRequestArgs(NULL, &es, NULL, NULL);
}

void wb_app_intellifont(void) {
    wb_app_fontviewer();
}
