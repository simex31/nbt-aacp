// Host test of title_wait.hpp: the track list's title after a skip.
//   g++ -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_title_wait_host.cpp -o /tmp/ttw && /tmp/ttw
#include "title_wait.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

int main() {
    using namespace titlewait;
    {
        Wait w;
        check("no skip: the title as it is", !waiting(w, "A", 1000));
    }
    {
        Wait w;
        skipped(w, "A", true, 1000);
        check("next: the old title is not shown", waiting(w, "A", 1000) && waiting(w, "A", 1900));
        check("next: an empty title is not the new one", waiting(w, "", 1950));
        check("next: the new title is shown at once", !waiting(w, "B", 2000));
        check("the wait is over then, also for the old title", !waiting(w, "A", 2100));
    }
    {
        Wait w;
        skipped(w, "A", true, 1000);
        check("next, the same title: still waiting before the time", waiting(w, "A", 1000 + kNextMs - 1));
        check("next, the same title: shown again after the time", !waiting(w, "A", 1000 + kNextMs));
    }
    {
        Wait w;
        skipped(w, "A", false, 1000);
        check("previous: waiting before the time", waiting(w, "A", 1000 + kPreviousMs - 1));
        check("previous, the song from its start: its title again", !waiting(w, "A", 1000 + kPreviousMs));
    }
    {
        Wait w;
        skipped(w, "A", true, 1000);
        skipped(w, "A", true, 1500);
        check("two skips: the time counts from the last", waiting(w, "A", 1000 + kNextMs));
        check("two skips: a new title ends it", !waiting(w, "C", 1100 + kNextMs));
    }
    {
        Wait w;
        skipped(w, "", true, 1000);
        check("no title before: waiting", waiting(w, "", 1100));
        check("no title before: the first one is shown", !waiting(w, "B", 1200));
    }
    printf("%s: %d/%d\n", g_fail ? "FAIL" : "PASS", g_n - g_fail, g_n);
    return g_fail ? 1 : 0;
}
