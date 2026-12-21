/* Host platform: 0x2B host-platform-v1 frame validation. */
#include <assert.h>
#include <stdio.h>

#include "host_platform_frame.h"

static void accepts_known_platforms(void)
{
    const uint8_t macos[] = {0x2B, 1, 1, 0, 0};
    const uint8_t windows[] = {0x2B, 1, 2, 0, 0};
    slashvibe_host_platform_t platform = SLASHVIBE_HOST_PLATFORM_UNSPECIFIED;
    assert(slashvibe_host_platform_frame_parse(macos, sizeof(macos), &platform));
    assert(platform == SLASHVIBE_HOST_PLATFORM_MACOS);
    assert(slashvibe_host_platform_frame_parse(windows, sizeof(windows), &platform));
    assert(platform == SLASHVIBE_HOST_PLATFORM_WINDOWS);
}

static void rejects_malformed_frames(void)
{
    const uint8_t short_frame[] = {0x2B, 1, 2, 0};
    const uint8_t long_frame[] = {0x2B, 1, 2, 0, 0, 0};
    const uint8_t version_2[] = {0x2B, 2, 2, 0, 0};
    const uint8_t reserved_3[] = {0x2B, 1, 2, 1, 0};
    const uint8_t reserved_4[] = {0x2B, 1, 2, 0, 1};
    const uint8_t platform_0[] = {0x2B, 1, 0, 0, 0};
    const uint8_t platform_3[] = {0x2B, 1, 3, 0, 0};
    const struct {
        const uint8_t *frame;
        size_t size;
    } cases[] = {
        {short_frame, sizeof(short_frame)},
        {long_frame, sizeof(long_frame)},
        {version_2, sizeof(version_2)},
        {reserved_3, sizeof(reserved_3)},
        {reserved_4, sizeof(reserved_4)},
        {platform_0, sizeof(platform_0)},
        {platform_3, sizeof(platform_3)},
    };
    for(size_t index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        /* A rejected frame leaves the previous platform in place. */
        slashvibe_host_platform_t platform = SLASHVIBE_HOST_PLATFORM_MACOS;
        assert(!slashvibe_host_platform_frame_parse(cases[index].frame, cases[index].size,
                                                    &platform));
        assert(platform == SLASHVIBE_HOST_PLATFORM_MACOS);
    }
}

int main(void)
{
    accepts_known_platforms();
    rejects_malformed_frames();
    puts("Host platform frame checks passed");
    return 0;
}
