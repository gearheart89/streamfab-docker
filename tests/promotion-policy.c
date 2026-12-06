#include <assert.h>
#include "../rootfs/promotion-policy.h"

int main(void)
{
    SFPromotionEvidence e = {0};
    sf_promotion_observe(&e, 0, L"Easily convert & enhance any video - try UniFab!");
    sf_promotion_observe(&e, 1, L"Install in Background");
    sf_promotion_observe(&e, 1, L"Close");
    assert(sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Introducing Photo Example!");
    sf_promotion_observe(&e, 1, L"Install Now");
    sf_promotion_observe(&e, 1, L"No Thanks");
    assert(sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Could not install the update. Try again later.");
    sf_promotion_observe(&e, 1, L"Install");
    sf_promotion_observe(&e, 1, L"Close");
    assert(!sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Try StreamFab!");
    sf_promotion_observe(&e, 1, L"Install Now");
    sf_promotion_observe(&e, 1, L"Close");
    assert(!sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Try another installation method!");
    sf_promotion_observe(&e, 1, L"Install");
    sf_promotion_observe(&e, 1, L"Close");
    assert(!sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Try again later!");
    sf_promotion_observe(&e, 1, L"Install in Background");
    sf_promotion_observe(&e, 1, L"Close");
    assert(!sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Try another password to authorize StreamFab.");
    sf_promotion_observe(&e, 1, L"Close");
    assert(!sf_promotion_match(&e));

    e = (SFPromotionEvidence){0};
    sf_promotion_observe(&e, 0, L"Try Example today!");
    sf_promotion_observe(&e, 1, L"Install");
    assert(!sf_promotion_match(&e));
    return 0;
}
