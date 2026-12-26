/* Host unit test for shared PDF 1.4 engine (pdf_core.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pdf_core.h"

int main(int argc, char **argv) {
    const char *dir = (argc > 1) ? argv[1] : "docs/pdf";
    pdf_catalog_t cat;
    int n = pdf_catalog_load(dir, &cat);
    if (n != 10) {
        fprintf(stderr, "FAIL: expected 10 catalog entries, got %d\n", n);
        return 1;
    }
    printf("[PDF-CORE-TEST] Loaded catalog: %d manuals\n", n);

    for (int i = 0; i < n; i++) {
        pdf_doc_t *doc = pdf_doc_open(cat.items[i].path);
        if (!doc) {
            fprintf(stderr, "FAIL: could not open %s\n", cat.items[i].path);
            return 1;
        }
        if (doc->num_pages != cat.items[i].pages) {
            fprintf(stderr, "FAIL: %s page mismatch: parsed=%d catalog=%d\n",
                    cat.items[i].filename, doc->num_pages, cat.items[i].pages);
            pdf_doc_close(doc);
            return 1;
        }
        if (doc->num_outlines <= 0) {
            fprintf(stderr, "FAIL: %s has 0 outlines\n", cat.items[i].filename);
            pdf_doc_close(doc);
            return 1;
        }
        pdf_doc_ensure_page(doc, 0);
        if (doc->pages[0].num_runs < 10) {
            fprintf(stderr, "FAIL: %s page 0 has too few text runs (%d)\n",
                    cat.items[i].filename, doc->pages[0].num_runs);
            pdf_doc_close(doc);
            return 1;
        }
        printf("  [OK] %s: pages=%d outlines=%d p0_runs=%d p0_rects=%d p0_links=%d\n",
               cat.items[i].filename, doc->num_pages, doc->num_outlines,
               doc->pages[0].num_runs, doc->pages[0].num_rects, doc->pages[0].num_links);
        pdf_doc_close(doc);
    }

    const char *queries[] = {"toolbar.library", "amigaconv", "GDrive", "SetCPU", "Ai XBench"};
    for (int q = 0; q < 5; q++) {
        pdf_search_hit_t hits[64];
        int nh = pdf_catalog_search(&cat, queries[q], hits, 64);
        if (nh <= 0) {
            fprintf(stderr, "FAIL: cross-manual search '%s' returned 0 hits\n", queries[q]);
            return 1;
        }
        printf("  [SEARCH] '%s' -> %d hit(s) (first: [%s] p.%d)\n",
               queries[q], nh, hits[0].doc_title, hits[0].page_idx + 1);
    }

    /* Smoke-test page & thumbnail rendering */
    pdf_doc_t *d0 = pdf_doc_open(cat.items[0].path);
    uint32_t *fb = (uint32_t *)calloc(800U * 600U, 4U);
    pdf_render_opts_t opts = {100, 0, PDF_THEME_LIGHT, 0, 0, "SetCPU", -1, -1};
    pdf_render_metrics_t m;
    pdf_render_page(fb, 800, 600, 0, 0, 800, 600, d0, 1, &opts, &m);
    pdf_render_thumb(fb, 800, 600, 4, 4, 80, 104, d0, 0, PDF_THEME_NIGHT);
    int non_zero = 0;
    for (int i = 0; i < 800 * 600; i++) if (fb[i] != 0) non_zero++;
    free(fb);
    pdf_doc_close(d0);
    if (non_zero < 100000) {
        fprintf(stderr, "FAIL: render output too sparse (%d px)\n", non_zero);
        return 1;
    }
    printf("[PDF-CORE-TEST] PASS (all 10 PDFs, outlines, links, search & render OK)\n");
    return 0;
}
