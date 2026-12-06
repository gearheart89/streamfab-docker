/* Fail closed: only classify dialogs with an installation offer, a safe close
 * action, and promotional language. Unknown or localized wording stays open. */
#ifndef STREAMFAB_PROMOTION_POLICY_H
#define STREAMFAB_PROMOTION_POLICY_H
#include <wchar.h>
#include <wctype.h>

typedef struct { int install_offer, close_action, marketing; } SFPromotionEvidence;

static void sf_promotion_observe(SFPromotionEvidence *e, int is_button, const wchar_t *text)
{
    wchar_t lower[1024];
    size_t i;
    const wchar_t *p;
    if (!text) return;
    for (i = 0; i + 1 < sizeof(lower) / sizeof(lower[0]) && text[i]; ++i)
        lower[i] = (wchar_t)towlower(text[i]);
    lower[i] = 0;
    if (is_button) {
        if (!wcscmp(lower, L"close") || !wcscmp(lower, L"not now") ||
            !wcscmp(lower, L"no thanks")) e->close_action = 1;
        if (!wcscmp(lower, L"install") || !wcscmp(lower, L"install now") ||
            !wcscmp(lower, L"install in background")) e->install_offer = 1;
        return;
    }
    /* Never classify a heading advertising StreamFab itself as a third-party
     * installation offer; leave it for the user to review. */
    if (wcsstr(lower, L"streamfab")) return;
    /* A short, emphatic heading is stronger than ordinary explanatory text.
     * Exclude retry instructions and require a separate install + close action. */
    p = lower;
    while (i <= 200 && i > 0 && lower[i - 1] == L'!' && (p = wcsstr(p, L"try ")) != NULL) {
        if ((p == lower || !iswalnum(p[-1])) && p[4] &&
            wcsncmp(p + 4, L"again", 5) && wcsncmp(p + 4, L"later", 5) &&
            wcsncmp(p + 4, L"another", 7) && wcsncmp(p + 4, L"to ", 3) &&
            wcsncmp(p + 4, L"using ", 6)) {
            e->marketing = 1;
            break;
        }
        p += 4;
    }
    if (i <= 200 && i > 0 && lower[i - 1] == L'!' &&
        (wcsstr(lower, L"special offer") || wcsstr(lower, L"limited-time offer") ||
         wcsstr(lower, L"introducing "))) e->marketing = 1;
}

static int sf_promotion_match(const SFPromotionEvidence *e)
{
    return e->install_offer && e->close_action && e->marketing;
}
#endif
