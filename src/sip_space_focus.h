#ifndef SIP_SPACE_FOCUS_H
#define SIP_SPACE_FOCUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIP_FOCUS_MAX_DISPLAYS 16
#define SIP_FOCUS_MAX_SPACES 128
#define SIP_FOCUS_MAX_PROVIDERS 4
#define SIP_MC_MAX_NODES 1024
#define SIP_FOCUS_UUID_SIZE 64
#define SIP_FOCUS_TIMEOUT_NS UINT64_C(4000000000)

struct sip_focus_rect { double x, y, w, h; };
struct sip_focus_display {
    uint32_t id;
    char uuid[SIP_FOCUS_UUID_SIZE];
    struct sip_focus_rect bounds;
    uint64_t visible;
};
struct sip_focus_space {
    uint64_t id;
    uint32_t display;
    char uuid[SIP_FOCUS_UUID_SIZE]; // Empty is allowed when SkyLight reports it explicitly.
    bool user;
};
struct sip_focus_world {
    struct sip_focus_display displays[SIP_FOCUS_MAX_DISPLAYS];
    struct sip_focus_space spaces[SIP_FOCUS_MAX_SPACES];
    size_t display_count, space_count;
    uint32_t active_display;
    uint32_t providers[SIP_FOCUS_MAX_PROVIDERS];
    size_t provider_count;
    uint64_t input;
    bool trusted, mission_control, input_raced_capture;
    char diagnostic[128]; // Capture failure only; not part of desktop identity.
};

enum sip_mc_role { SIP_MC_OTHER, SIP_MC_GROUP, SIP_MC_LIST, SIP_MC_BUTTON };
struct sip_mc_node {
    int parent;
    enum sip_mc_role role;
    char identifier[64];
    uint32_t display;
    struct sip_focus_rect bounds;
    bool has_bounds, press;
};
struct sip_mc_tree {
    uint32_t pid;
    size_t count;
    struct sip_mc_node nodes[SIP_MC_MAX_NODES];
};
enum sip_mc_probe { SIP_MC_INVALID = -1, SIP_MC_WAIT, SIP_MC_READY };
struct sip_mc_match { size_t display_node, list_node, button_node, ordinal, count; };

bool sip_focus_world_valid(const struct sip_focus_world *world);
const char *sip_focus_world_issue(const struct sip_focus_world *world);
bool sip_desktop_capture_world(struct sip_focus_world *world);
bool sip_focus_topology_equal(const struct sip_focus_world *a, const struct sip_focus_world *b);
enum sip_mc_probe sip_mc_map_target(const struct sip_mc_tree *tree, const struct sip_focus_world *world,
    uint64_t sid, struct sip_mc_match *match);

struct sip_focus_target { void *opaque; uint32_t provider; uint64_t input; };
struct sip_focus_ops {
    void *context;
    uint64_t (*now)(void *);
    bool (*capture)(void *, struct sip_focus_world *);
    bool (*open)(void *);
    enum sip_mc_probe (*locate)(void *, const struct sip_focus_world *, uint64_t, struct sip_focus_target *);
    bool (*press)(void *, struct sip_focus_target *);
    bool (*alive)(void *, const struct sip_focus_target *);
    bool (*cancel)(void *, const struct sip_focus_target *);
    void (*release)(void *, struct sip_focus_target *);
};
typedef void (*sip_focus_completion)(void *, bool, const char *);
enum sip_focus_result { SIP_FOCUS_FAILED = -1, SIP_FOCUS_PENDING, SIP_FOCUS_COMPLETE };
struct sip_focus_controller {
    struct sip_focus_ops ops;
    struct sip_focus_world initial;
    struct sip_focus_target target;
    uint64_t generation, deadline, sid;
    bool active, pressed, opened, input_after_press;
    sip_focus_completion done;
    void *done_context;
    char error[256];
};
enum sip_focus_result sip_focus_begin(struct sip_focus_controller *controller, const struct sip_focus_ops *ops,
    uint64_t sid, sip_focus_completion done, void *context);
enum sip_focus_result sip_focus_begin_on_display(struct sip_focus_controller *controller, const struct sip_focus_ops *ops,
    uint64_t sid, uint32_t required_display, sip_focus_completion done, void *context);
void sip_focus_observe(struct sip_focus_controller *controller, uint64_t generation);

// Event-loop-owned native service. Test suites replace its adapters before requests.
enum sip_focus_result sip_space_focus_request(uint64_t sid, sip_focus_completion done, void *context);
enum sip_focus_result sip_space_focus_request_for_display(uint64_t sid, uint32_t display, sip_focus_completion done, void *context);
const char *sip_space_focus_error(void);
bool sip_space_focus_preflight(char *message, size_t capacity);
void sip_space_focus_tick(uint64_t generation, bool timer);
void sip_space_focus_notify(void);

#endif
