/* test_lockdown.c - S-m6: a release device that is not protected does not sell. */
#include "sb_lockdown.h"
#include "sb_test.h"

SB_TEST(all_of_it_or_nothing)
{
    unsigned i;

    for (i = 0; i < 16u; i++) {
        const sb_lockdown_t l = { .device_key = (i & 1u) != 0u,
                                  .nvs_key = (i & 2u) != 0u,
                                  .secure_boot = (i & 4u) != 0u,
                                  .flash_encryption = (i & 8u) != 0u };
        const char *missing = sb_lockdown_missing(&l);

        SB_CHECK_EQ_I(missing == NULL, i == 15u);
        SB_CHECK(missing == NULL || strlen(missing) <= 40u);
    }
}

SB_TEST(each_part_has_its_own_words)
{
    sb_lockdown_t l = { true, true, true, true };

    SB_CHECK(sb_lockdown_missing(&l) == NULL);
    l.device_key = false;
    SB_CHECK_STR(sb_lockdown_missing(&l), "The device key is not protected");
    l = (sb_lockdown_t){ true, false, true, true };
    SB_CHECK_STR(sb_lockdown_missing(&l), "The storage key is not protected");
    l = (sb_lockdown_t){ true, true, false, true };
    SB_CHECK_STR(sb_lockdown_missing(&l), "Secure Boot is off");
    l = (sb_lockdown_t){ true, true, true, false };
    SB_CHECK_STR(sb_lockdown_missing(&l), "Flash encryption is not in release mode");
}

int main(void)
{
    sb_test_begin("lockdown (protection of a release device)");
    SB_RUN(all_of_it_or_nothing);
    SB_RUN(each_part_has_its_own_words);
    return sb_test_end();
}
