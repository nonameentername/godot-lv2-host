#ifndef LV2_HOST_H
#define LV2_HOST_H

#include "audio_plugin_host_backend.h"

#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/data-access/data-access.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/log/log.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/port-props/port-props.h>
#include <lv2/presets/presets.h>
#include <lv2/state/state.h>
#include <lv2/ui/ui.h>
#include <lv2/units/units.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>

#include <lilv/lilv.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lv2_backend {

struct URIDs {
    LV2_URID atom_Int{};
    LV2_URID atom_Float{};
    LV2_URID param_sr{};
    LV2_URID buf_nom{};
    LV2_URID buf_min{};
    LV2_URID buf_max{};
    LV2_URID buf_seq{};
    LV2_URID atom_Sequence{};
    LV2_URID atom_FrameTime{};
    LV2_URID atom_eventTransfer{};
    LV2_URID midi_MidiEvent{};
    LV2_URID log_Error{};
    LV2_URID log_Warning{};
    LV2_URID log_Note{};
    LV2_URID log_Trace{};
};

struct AtomIn {
    uint32_t index{};
    bool midi{};
    std::vector<std::max_align_t> buf;
    LV2_Atom_Sequence *seq{nullptr};
    LV2_Atom_Forge forge{};
};

struct AtomOut {
    uint32_t index{};
    bool midi{};
    std::vector<std::max_align_t> buf;
    LV2_Atom_Sequence *seq{nullptr};
};

struct Lv2Control {
    uint32_t port_index{};
    std::string symbol;
    std::string name;
    std::string unit;
    float def{};
    float min{};
    float max{};
    bool logarithmic{};
    bool integer{};
    bool enumeration{};
    bool toggle{};
    std::vector<std::pair<std::string, float>> choices;
};

struct Lv2PluginInfo {
    std::string uri;
    std::string name;
};

struct LilvWorldDeleter {
    void operator()(LilvWorld *w) const {
        if (w) {
            lilv_world_free(w);
        }
    }
};

using LilvWorldPtr = std::shared_ptr<LilvWorld>;

LilvWorldPtr create_and_load_world(const std::string &search_path);
std::vector<Lv2PluginInfo> list_world_plugins(LilvWorld *world, bool include_names);
bool world_has_plugin(LilvWorld *world, const std::string &uri);
std::string resolve_world_plugin_name(LilvWorld *world, const std::string &uri);

class Lv2Host {
private:
    static char *s_state_abs_path(LV2_State_Map_Path_Handle, const char *p);
    static char *s_state_abspath_to_abstract(LV2_State_Map_Path_Handle, const char *abs);
    static char *s_state_make_path(LV2_State_Make_Path_Handle, const char *leaf);
    static void s_state_free_path(LV2_State_Free_Path_Handle, char *p);

    std::string port_symbol(const LilvPort *cport) const;
    uint32_t lookup_port_index_by_symbol(const char *sym) const;
    void init_nodes();
    void free_nodes();
    void clear_port_buffers();
    void cleanup_instance();

    double sr{48000.0};
    int32_t max_frames{1024};
    uint32_t seq_bytes{4096};
    bool active{false};

    LilvWorldPtr world_owner;
    LilvWorld *world{nullptr};
    const LilvPlugins *plugins{nullptr};
    const LilvPlugin *plugin{nullptr};
    LilvInstance *inst{nullptr};
    const LV2_Descriptor *desc{nullptr};

    LilvNode *AUDIO{nullptr};
    LilvNode *CONTROL{nullptr};
    LilvNode *CV{nullptr};
    LilvNode *INPUT{nullptr};
    LilvNode *OUTPUT{nullptr};
    LilvNode *ATOM{nullptr};
    LilvNode *SEQUENCE{nullptr};
    LilvNode *BUFTYPE{nullptr};
    LilvNode *SUPPORTS{nullptr};
    LilvNode *MIDI_EVENT{nullptr};
    LilvNode *PRESETS{nullptr};

    uint32_t num_ports{0};
    uint32_t num_audio_in{0};
    uint32_t num_audio_out{0};

    LV2_URID_Map map{};
    LV2_Feature feat_map{};
    LV2_URID next_urid{1};
    std::unordered_map<std::string, LV2_URID> dict;
    std::unordered_map<LV2_URID, std::string> rev;
    std::unordered_map<std::string, uint32_t> symbol_to_index;

    LV2_URID_Unmap unmap{};
    LV2_Feature feat_unmap{};

    URIDs urids{};

    float sr_f{48000.0f};
    uint32_t nom{1024};
    uint32_t min_blk{1024};
    uint32_t max_blk{1024};
    uint32_t seq{4096};
    LV2_Options_Option opts[6]{};
    LV2_Feature feat_opts{};

    LV2_Feature feat_buf_fixed{};
    LV2_Feature feat_buf_bounded{};
    LV2_Feature feat_buf_pow2{};
    LV2_Log_Log log{};
    LV2_Feature feat_log{};
    LV2_Feature feat_worker{};

    LV2_State_Map_Path state_map{};
    LV2_State_Make_Path state_make{};
    LV2_State_Free_Path state_free{};
    LV2_Feature feat_state_map{};
    LV2_Feature feat_state_make{};
    LV2_Feature feat_state_free{};

    const LV2_Feature *features[12]{};

    std::vector<float *> port_buffers;
    std::vector<uint32_t> control_scalar_ports;
    std::vector<float *> cv_heap;

    std::vector<std::vector<float>> audio_in_buffers;
    std::vector<std::vector<float>> audio_out_buffers;
    std::vector<float *> audio_in_ptrs;
    std::vector<float *> audio_out_ptrs;

    std::vector<AtomIn> atom_inputs;
    std::vector<AtomOut> atom_outputs;
    uint32_t seq_capacity_hint{4096};

    std::mutex midi_in_mutex;
    std::vector<std::deque<AudioPluginHostMidiEvent>> midi_in_queues;
    std::mutex midi_out_mutex;
    std::vector<std::deque<AudioPluginHostMidiEvent>> midi_out_queues;

    std::vector<Lv2Control> control_inputs;
    std::vector<Lv2Control> control_outputs;

    static LV2_URID s_map_cb(LV2_URID_Map_Handle, const char *uri);
    static const char *s_unmap_cb(LV2_URID_Unmap_Handle, LV2_URID urid);
    LV2_URID map_uri(const char *uri);
    void premap_common_uris();
    void rebuild_options(int32_t p_frames);

    static int s_log_printf(LV2_Log_Handle, LV2_URID type, const char *fmt, ...);
    static int s_log_vprintf(LV2_Log_Handle, LV2_URID type, const char *fmt, va_list ap);

    struct WorkerState {
        const LV2_Worker_Interface *iface = nullptr;
        LV2_Handle handle = nullptr;
        LV2_Worker_Schedule sched{};
        std::vector<std::vector<uint8_t>> requests;
        std::vector<std::vector<uint8_t>> responses;
    } worker{};

    static LV2_Worker_Status s_schedule_work(LV2_Worker_Schedule_Handle, uint32_t size, const void *data);
    static LV2_Worker_Status s_worker_respond(LV2_Worker_Respond_Handle, uint32_t size, const void *data);

    static void s_set_port_value(const char *port_symbol, void *user_data, const void *value, uint32_t size,
                                 uint32_t type_urid);
    static const void *s_get_port_value(const char *port_symbol, void *user_data, uint32_t *size, uint32_t *type);
    void set_port_value_impl(const char *port_symbol, const void *value, uint32_t size, uint32_t type_urid);
    const void *get_port_value_impl(const char *port_symbol, uint32_t *size, uint32_t *type) const;

    struct QueuedAtomEvent {
        uint32_t port_index{};
        std::vector<uint8_t> data;
    };

    std::mutex ui_atom_mutex;
    std::deque<QueuedAtomEvent> ui_to_dsp_atoms;
    std::deque<QueuedAtomEvent> dsp_to_ui_atoms;

    struct UiState {
        bool open = false;
        bool floating = false;
        void *lib_handle = nullptr;
        const LV2UI_Descriptor *desc = nullptr;
        LV2UI_Handle handle = nullptr;
        LV2UI_Widget widget = nullptr;
        const LV2UI_Idle_Interface *idle_iface = nullptr;
        const LV2UI_Resize *plugin_resize_iface = nullptr;
        const LV2UI_Show_Interface *show_iface = nullptr;
        AudioPluginHostUiHostCallbacks host_callbacks{};
        LV2UI_Resize host_resize{};
        LV2UI_Port_Map port_map{};
        LV2UI_Port_Subscribe port_subscribe{};
        LV2_Extension_Data_Feature data_access{};
        int32_t width = 640;
        int32_t height = 480;
        bool in_instantiate = false;
        bool resized_during_instantiate = false;
        std::vector<float> last_port_values;
        std::vector<uint8_t> last_port_valid;
    } ui_state{};

    static void s_ui_write_function(LV2UI_Controller controller, uint32_t port_index, uint32_t buffer_size,
                                    uint32_t port_protocol, const void *buffer);
    static int s_ui_resize(LV2UI_Feature_Handle handle, int width, int height);
    static uint32_t s_ui_port_index(LV2UI_Feature_Handle handle, const char *port_symbol);
    static uint32_t s_ui_subscribe(LV2UI_Feature_Handle handle, uint32_t port_index, uint32_t protocol,
                                   const LV2_Feature *const *features);
    static uint32_t s_ui_unsubscribe(LV2UI_Feature_Handle handle, uint32_t port_index, uint32_t protocol,
                                     const LV2_Feature *const *features);

    const LilvUI *find_preferred_ui(LilvUIs **out_uis, bool &out_is_floating) const;
    void push_control_ports_to_ui(bool force_all);

    void wire_worker_interface();
    void rt_deliver_worker_responses();
    void non_rt_do_worker_requests();

    static bool fill_parameter_info(const Lv2Control &ctrl, int32_t index, bool is_output,
                                    AudioPluginHostParamInfo *out_info);

public:
    Lv2Host(LilvWorldPtr p_world, double sample_rate, int32_t block_size, uint32_t seq_bytes = 4096);
    ~Lv2Host();

    Lv2Host(const Lv2Host &) = delete;
    Lv2Host &operator=(const Lv2Host &) = delete;

    bool load_plugin(const std::string &plugin_uri);
    bool prepare(int32_t p_frames);
    bool activate();
    void deactivate();
    int32_t perform(int32_t p_frames);

    int32_t get_input_channel_count() const;
    int32_t get_output_channel_count() const;
    float *get_input_channel_buffer(int32_t p_channel);
    float *get_output_channel_buffer(int32_t p_channel);

    int32_t get_input_midi_count() const;
    int32_t get_output_midi_count() const;
    void write_midi_in(int32_t p_bus, const AudioPluginHostMidiEvent &p_event);
    bool read_midi_out(int32_t p_bus, AudioPluginHostMidiEvent &p_event);

    int32_t get_input_parameter_count() const;
    int32_t get_output_parameter_count() const;
    bool get_input_parameter_info(int32_t p_index, AudioPluginHostParamInfo *out_info) const;
    bool get_output_parameter_info(int32_t p_index, AudioPluginHostParamInfo *out_info) const;
    static void free_parameter_info(AudioPluginHostParamInfo *info);

    float get_input_parameter_value(int32_t p_index) const;
    void set_input_parameter_value(int32_t p_index, float p_value);
    float get_output_parameter_value(int32_t p_index) const;
    void set_output_parameter_value(int32_t p_index, float p_value);

    std::vector<std::string> get_presets() const;
    bool load_preset(const std::string &preset);

    bool get_state(std::vector<uint8_t> &out_bytes);
    bool set_state(const uint8_t *data, size_t size);

    int has_ui() const;
    bool open_ui(const char *window_api, void *parent_window, const AudioPluginHostUiHostCallbacks *callbacks,
                 int32_t *out_width, int32_t *out_height, int *out_resizable);
    void resize_ui(int32_t width, int32_t height);
    void poll_ui();
    void close_ui();

    void dump_info() const;
};

} // namespace lv2_backend

#endif // LV2_HOST_H
