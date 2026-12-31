// What happens later: the answers, the background and what somebody else does. Each thing has its
// moment, which the choices of the step that made it say, so anything may go between two others.
#include "simulator/simulator.h"

#include "test.h"

#include <stdint.h>

#define LATER_MAX 12U
#define NEVER_OF 8U
#define DOES_AT_ONCE 64U

void sim_later(
    sim *self, void (*run)(sim *self, const sim_event *event), uint32_t who, uint32_t request) {
    const uint32_t order = sim_number(self);
    // It does not take choices of the step: who asks for something does not know what comes.
    test_random random = {.state = self->choices_first ^ (order * 0x9E3779B97F4A7C15U)};
    const uint32_t wait = self->choices_first == 0 ? 0 : test_random_next(&random) % LATER_MAX;
    const bool is_never = self->choices_first != 0 && test_random_next(&random) % NEVER_OF == 0;
    if (is_never || self->events_count == SIM_EVENTS_MAX) return;
    self->events[self->events_count] = (sim_event){.run = run,
        .due = self->clock + wait,
        .order = order,
        .who = who,
        .request = request,
        .choices = self->choices_first == 0 ? 0 : test_random_next(&random)};
    self->events_count += 1;
}

/// The one that goes first of what is due, or `events_count`.
static uint32_t later_first(const sim *self) {
    uint32_t first = self->events_count;
    for (uint32_t index = 0; index < self->events_count; index += 1) {
        const sim_event *event = &self->events[index];
        if (event->due > self->clock) continue;
        if (first < self->events_count) {
            const sim_event *best = &self->events[first];
            if (event->due > best->due) continue;
            if (event->due == best->due && event->order > best->order) continue;
        }
        first = index;
    }
    return first;
}

void sim_events_run(sim *self) {
    self->clock += 1;
    for (uint32_t done = 0; done < DOES_AT_ONCE && !self->has_ended; done += 1) {
        const uint32_t first = later_first(self);
        if (first == self->events_count) return;
        const sim_event event = self->events[first];
        self->events_count -= 1;
        self->events[first] = self->events[self->events_count];
        sim_choices_set(self, event.choices, UINT32_MAX);
        event.run(self, &event);
    }
}
