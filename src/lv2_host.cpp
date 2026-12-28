#include "lv2_host.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>

namespace lv2_backend {

namespace {

namespace fs = std::filesystem;

inline const char *cstr_or(const char *s, const char *fb = "") {
    return s ? s : fb;
}

inline std::string to_string_safe(const char *s, const char *fb = "") {
    return std::string(s ? s : fb);
}

char *dup_cstr(const std::string &s) {
    char *copy = static_cast<char *>(std::malloc(s.size() + 1));
    if (copy) {
        std::memcpy(copy, s.c_str(), s.size() + 1);
    }
    return copy;
}

std::string to_lower_ascii(std::string s) {
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

bool ends_with_lv2(const std::string &path) {
    if (path.size() < 4) {
        return false;
    }
    return to_lower_ascii(path.substr(path.size() - 4)) == ".lv2";
}

void split_path_list(const std::string &list, std::vector<std::string> &out) {
#if defined(_WIN32)
    constexpr char SEP = ';';
#else
    constexpr char SEP = ':';
#endif
    size_t start = 0;
    while (start <= list.size()) {
        size_t pos = list.find(SEP, start);
        std::string item = (pos == std::string::npos) ? list.substr(start) : list.substr(start, pos - start);
        if (!item.empty()) {
            out.push_back(item);
        }
        if (pos == std::string::npos) {
            break;
        }
        start = pos + 1;
    }
}

void load_bundle_dir(LilvWorld *world, const fs::path &bundle_path) {
    std::error_code ec;
    fs::path abs_path = fs::weakly_canonical(bundle_path, ec);
    if (ec) {
        abs_path = bundle_path;
    }
    std::string dir_str = abs_path.string();
    if (!dir_str.empty() && dir_str.back() != '/' && dir_str.back() != '\\') {
        dir_str.push_back('/');
    }
    LilvNode *uri_node = lilv_new_file_uri(world, nullptr, dir_str.c_str());
    if (uri_node) {
        lilv_world_load_bundle(world, uri_node);
        lilv_node_free(uri_node);
    }
}

void load_search_path_bundles(LilvWorld *world, const std::string &search_path) {
    if (!world || search_path.empty()) {
        return;
    }
    std::vector<std::string> roots;
    split_path_list(search_path, roots);

    std::error_code ec;
    for (const auto &root_str : roots) {
        fs::path root(root_str);
        if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
            continue;
        }
        if (ends_with_lv2(root.filename().string()) && fs::is_regular_file(root / "manifest.ttl", ec)) {
            load_bundle_dir(world, root);
            continue;
        }
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && it != end; it.increment(ec)) {
            if (!it->is_directory(ec)) {
                continue;
            }
            const fs::path p = it->path();
            if (ends_with_lv2(p.filename().string()) && fs::is_regular_file(p / "manifest.ttl", ec)) {
                load_bundle_dir(world, p);
                it.disable_recursion_pending();
            }
        }
    }
}

} // namespace

LilvWorldPtr create_and_load_world(const std::string &search_path) {
    LilvWorldPtr world(lilv_world_new(), LilvWorldDeleter{});
    if (!world) {
        return nullptr;
    }
    if (!search_path.empty()) {
        load_search_path_bundles(world.get(), search_path);
        lilv_world_load_specifications(world.get());
        lilv_world_load_plugin_classes(world.get());
    } else if (const char *env_path = std::getenv("LV2_PATH"); env_path && env_path[0] != '\0') {
        load_search_path_bundles(world.get(), env_path);
        lilv_world_load_specifications(world.get());
        lilv_world_load_plugin_classes(world.get());
    } else {
        lilv_world_load_all(world.get());
    }
    return world;
}

std::vector<Lv2PluginInfo> list_world_plugins(LilvWorld *world, bool include_names) {
    std::vector<Lv2PluginInfo> result;
    if (!world) {
        return result;
    }
    const LilvPlugins *all_plugins = lilv_world_get_all_plugins(world);
    if (!all_plugins) {
        return result;
    }
    LILV_FOREACH(plugins, i, all_plugins) {
        const LilvPlugin *p = lilv_plugins_get(all_plugins, i);
        const LilvNode *uri_node = lilv_plugin_get_uri(p);
        if (!uri_node) {
            continue;
        }
        Lv2PluginInfo info{};
        info.uri = to_string_safe(lilv_node_as_string(uri_node));
        if (include_names) {
            LilvNode *name_node = lilv_plugin_get_name(p);
            if (name_node) {
                info.name = to_string_safe(lilv_node_as_string(name_node));
                lilv_node_free(name_node);
            }
        }
        result.push_back(std::move(info));
    }
    return result;
}

bool world_has_plugin(LilvWorld *world, const std::string &uri) {
    if (!world || uri.empty()) {
        return false;
    }
    const LilvPlugins *all_plugins = lilv_world_get_all_plugins(world);
    if (!all_plugins) {
        return false;
    }
    LilvNode *uri_node = lilv_new_uri(world, uri.c_str());
    if (!uri_node) {
        return false;
    }
    const LilvPlugin *found = lilv_plugins_get_by_uri(all_plugins, uri_node);
    lilv_node_free(uri_node);
    return found != nullptr;
}

std::string resolve_world_plugin_name(LilvWorld *world, const std::string &uri) {
    if (!world || uri.empty()) {
        return {};
    }
    const LilvPlugins *all_plugins = lilv_world_get_all_plugins(world);
    if (!all_plugins) {
        return {};
    }
    LilvNode *uri_node = lilv_new_uri(world, uri.c_str());
    if (!uri_node) {
        return {};
    }
    const LilvPlugin *found = lilv_plugins_get_by_uri(all_plugins, uri_node);
    lilv_node_free(uri_node);
    if (!found) {
        return {};
    }
    std::string name;
    LilvNode *name_node = lilv_plugin_get_name(found);
    if (name_node) {
        name = to_string_safe(lilv_node_as_string(name_node));
        lilv_node_free(name_node);
    }
    return name;
}

// ===== Lv2Host =====

Lv2Host::Lv2Host(LilvWorldPtr p_world, double sample_rate, int32_t block_size, uint32_t seq_bytes_in)
    : sr(sample_rate > 0.0 ? sample_rate : 48000.0), max_frames(block_size > 0 ? block_size : 1024),
      seq_bytes(seq_bytes_in), world_owner(std::move(p_world)), world(world_owner.get()) {
    const uint32_t min_header = static_cast<uint32_t>(sizeof(LV2_Atom) + sizeof(LV2_Atom_Sequence_Body));
    seq_capacity_hint = std::max<uint32_t>(seq_bytes, min_header + 256);

    map.handle = this;
    map.map = &Lv2Host::s_map_cb;
    feat_map.URI = LV2_URID__map;
    feat_map.data = &map;

    unmap.handle = this;
    unmap.unmap = &Lv2Host::s_unmap_cb;
    feat_unmap.URI = LV2_URID__unmap;
    feat_unmap.data = &unmap;

    premap_common_uris();
    rebuild_options(max_frames);

    feat_buf_fixed.URI = LV2_BUF_SIZE__fixedBlockLength;
    feat_buf_bounded.URI = LV2_BUF_SIZE__boundedBlockLength;
    feat_buf_pow2.URI = LV2_BUF_SIZE__powerOf2BlockLength;

    log.handle = this;
    log.printf = &Lv2Host::s_log_printf;
    log.vprintf = &Lv2Host::s_log_vprintf;
    feat_log.URI = LV2_LOG__log;
    feat_log.data = &log;

    worker.sched.handle = &worker;
    worker.sched.schedule_work = &Lv2Host::s_schedule_work;
    feat_worker.URI = LV2_WORKER__schedule;
    feat_worker.data = &worker.sched;

    state_map.handle = this;
    state_map.absolute_path = &Lv2Host::s_state_abs_path;
    state_map.abstract_path = &Lv2Host::s_state_abspath_to_abstract;
    state_make.handle = this;
    state_make.path = &Lv2Host::s_state_make_path;
    state_free.handle = this;
    state_free.free_path = &Lv2Host::s_state_free_path;
    feat_state_map.URI = LV2_STATE__mapPath;
    feat_state_map.data = &state_map;
    feat_state_make.URI = LV2_STATE__makePath;
    feat_state_make.data = &state_make;
    feat_state_free.URI = LV2_STATE__freePath;
    feat_state_free.data = &state_free;

    features[0] = &feat_map;
    features[1] = &feat_unmap;
    features[2] = &feat_opts;
    features[3] = &feat_buf_fixed;
    features[4] = &feat_buf_bounded;
    features[5] = &feat_buf_pow2;
    features[6] = &feat_log;
    features[7] = &feat_worker;
    features[8] = &feat_state_map;
    features[9] = &feat_state_make;
    features[10] = &feat_state_free;
    features[11] = nullptr;

    init_nodes();
}

Lv2Host::~Lv2Host() {
    cleanup_instance();
    free_nodes();
}

void Lv2Host::init_nodes() {
    if (!world) {
        return;
    }
    plugins = lilv_world_get_all_plugins(world);
    AUDIO = lilv_new_uri(world, LILV_URI_AUDIO_PORT);
    CONTROL = lilv_new_uri(world, LILV_URI_CONTROL_PORT);
    CV = lilv_new_uri(world, LILV_URI_CV_PORT);
    INPUT = lilv_new_uri(world, LILV_URI_INPUT_PORT);
    OUTPUT = lilv_new_uri(world, LILV_URI_OUTPUT_PORT);
    ATOM = lilv_new_uri(world, LV2_ATOM__AtomPort);
    SEQUENCE = lilv_new_uri(world, LV2_ATOM__Sequence);
    BUFTYPE = lilv_new_uri(world, LV2_ATOM__bufferType);
    SUPPORTS = lilv_new_uri(world, LV2_ATOM__supports);
    MIDI_EVENT = lilv_new_uri(world, LV2_MIDI__MidiEvent);
    PRESETS = lilv_new_uri(world, LV2_PRESETS__Preset);
}

void Lv2Host::free_nodes() {
    auto free_node = [](LilvNode *&n) {
        if (n) {
            lilv_node_free(n);
            n = nullptr;
        }
    };
    free_node(AUDIO);
    free_node(CONTROL);
    free_node(CV);
    free_node(INPUT);
    free_node(OUTPUT);
    free_node(ATOM);
    free_node(SEQUENCE);
    free_node(BUFTYPE);
    free_node(SUPPORTS);
    free_node(MIDI_EVENT);
    free_node(PRESETS);
}

void Lv2Host::clear_port_buffers() {
    if (inst) {
        for (uint32_t i = 0; i < num_ports; ++i) {
            lilv_instance_connect_port(inst, i, nullptr);
        }
    }
    for (uint32_t idx : control_scalar_ports) {
        if (idx < port_buffers.size()) {
            delete port_buffers[idx];
            port_buffers[idx] = nullptr;
        }
    }
    control_scalar_ports.clear();
    for (float *ptr : cv_heap) {
        delete[] ptr;
    }
    cv_heap.clear();
    port_buffers.clear();
    audio_in_buffers.clear();
    audio_out_buffers.clear();
    audio_in_ptrs.clear();
    audio_out_ptrs.clear();
    atom_inputs.clear();
    atom_outputs.clear();
    control_inputs.clear();
    control_outputs.clear();
    symbol_to_index.clear();
    num_audio_in = 0;
    num_audio_out = 0;
}

void Lv2Host::cleanup_instance() {
    deactivate();
    clear_port_buffers();
    worker.iface = nullptr;
    worker.handle = nullptr;
    worker.requests.clear();
    worker.responses.clear();
    if (inst) {
        lilv_instance_free(inst);
        inst = nullptr;
    }
    desc = nullptr;
    plugin = nullptr;
    num_ports = 0;
}

bool Lv2Host::load_plugin(const std::string &plugin_uri) {
    cleanup_instance();
    if (!world || !plugins || plugin_uri.empty()) {
        return false;
    }

    LilvNode *uri_node = lilv_new_uri(world, plugin_uri.c_str());
    if (!uri_node) {
        return false;
    }
    plugin = lilv_plugins_get_by_uri(plugins, uri_node);
    lilv_node_free(uri_node);
    if (!plugin) {
        return false;
    }

    num_ports = lilv_plugin_get_num_ports(plugin);
    inst = lilv_plugin_instantiate(plugin, sr, features);
    if (!inst) {
        plugin = nullptr;
        num_ports = 0;
        return false;
    }

    desc = lilv_instance_get_descriptor(inst);
    wire_worker_interface();
    return true;
}

void Lv2Host::wire_worker_interface() {
    if (!desc || !desc->extension_data || !inst) {
        return;
    }
    worker.iface = static_cast<const LV2_Worker_Interface *>(desc->extension_data(LV2_WORKER__interface));
    worker.handle = lilv_instance_get_handle(inst);
}

std::string Lv2Host::port_symbol(const LilvPort *cport) const {
    const LilvNode *sym = lilv_port_get_symbol(plugin, cport);
    return to_string_safe(sym ? lilv_node_as_string(sym) : nullptr);
}

uint32_t Lv2Host::lookup_port_index_by_symbol(const char *sym) const {
    if (!sym) {
        return UINT32_MAX;
    }
    auto it = symbol_to_index.find(sym);
    return (it == symbol_to_index.end()) ? UINT32_MAX : it->second;
}

bool Lv2Host::prepare(int32_t p_frames) {
    if (!plugin || !inst) {
        return false;
    }
    if (p_frames <= 0) {
        p_frames = max_frames > 0 ? max_frames : 1024;
    }
    max_frames = p_frames;
    rebuild_options(max_frames);

    clear_port_buffers();

    const uint32_t min_header = static_cast<uint32_t>(sizeof(LV2_Atom) + sizeof(LV2_Atom_Sequence_Body));
    if (seq_capacity_hint < min_header) {
        seq_capacity_hint = min_header + 256;
    }

    port_buffers.assign(num_ports, nullptr);
    cv_heap.assign(num_ports, nullptr);

    // Pass 1: classify ports, allocate scalar control ports, prepare atom sequences
    for (uint32_t i = 0; i < num_ports; ++i) {
        const LilvPort *cport = lilv_plugin_get_port_by_index(plugin, i);
        const bool is_audio = lilv_port_is_a(plugin, cport, AUDIO);
        const bool is_control = lilv_port_is_a(plugin, cport, CONTROL);
        const bool is_input = lilv_port_is_a(plugin, cport, INPUT);
        const bool is_output = lilv_port_is_a(plugin, cport, OUTPUT);

        if (is_audio && is_input) {
            ++num_audio_in;
        }
        if (is_audio && is_output) {
            ++num_audio_out;
        }

        if (is_control) {
            LilvNode *d = nullptr;
            LilvNode *mn = nullptr;
            LilvNode *mx = nullptr;
            lilv_port_get_range(plugin, cport, &d, &mn, &mx);
            float def = 0.0f;
            if (d) {
                if (lilv_node_is_float(d)) {
                    def = lilv_node_as_float(d);
                } else if (lilv_node_is_int(d)) {
                    def = static_cast<float>(lilv_node_as_int(d));
                }
            }
            port_buffers[i] = new float(def);
            lilv_instance_connect_port(inst, i, port_buffers[i]);
            control_scalar_ports.push_back(i);
            if (d) {
                lilv_node_free(d);
            }
            if (mn) {
                lilv_node_free(mn);
            }
            if (mx) {
                lilv_node_free(mx);
            }
        }

        if (lilv_port_is_a(plugin, cport, ATOM) && is_input) {
            bool is_sequence = false;
            bool supports_midi = false;
            LilvNodes *buftypes = lilv_port_get_value(plugin, cport, BUFTYPE);
            if (buftypes) {
                LILV_FOREACH(nodes, it, buftypes) {
                    if (lilv_node_equals(lilv_nodes_get(buftypes, it), SEQUENCE)) {
                        is_sequence = true;
                    }
                }
                lilv_nodes_free(buftypes);
            }
            LilvNodes *supp = lilv_port_get_value(plugin, cport, SUPPORTS);
            if (supp) {
                LILV_FOREACH(nodes, it2, supp) {
                    if (lilv_node_equals(lilv_nodes_get(supp, it2), MIDI_EVENT)) {
                        supports_midi = true;
                    }
                }
                lilv_nodes_free(supp);
            }
            if (is_sequence) {
                AtomIn a{};
                a.index = i;
                a.midi = supports_midi;
                const size_t W = sizeof(std::max_align_t);
                const size_t words = (seq_capacity_hint + W - 1) / W;
                a.buf.assign(words, {});
                a.seq = reinterpret_cast<LV2_Atom_Sequence *>(a.buf.data());
                lv2_atom_forge_init(&a.forge, &map);
                atom_inputs.push_back(std::move(a));
            }
        }

        if (lilv_port_is_a(plugin, cport, ATOM) && is_output) {
            bool is_sequence = false;
            bool supports_midi = false;
            LilvNodes *buftypes = lilv_port_get_value(plugin, cport, BUFTYPE);
            if (buftypes) {
                LILV_FOREACH(nodes, it, buftypes) {
                    if (lilv_node_equals(lilv_nodes_get(buftypes, it), SEQUENCE)) {
                        is_sequence = true;
                    }
                }
                lilv_nodes_free(buftypes);
            }
            LilvNodes *supp = lilv_port_get_value(plugin, cport, SUPPORTS);
            if (supp) {
                LILV_FOREACH(nodes, it2, supp) {
                    if (lilv_node_equals(lilv_nodes_get(supp, it2), MIDI_EVENT)) {
                        supports_midi = true;
                    }
                }
                lilv_nodes_free(supp);
            }
            if (is_sequence) {
                AtomOut o{};
                o.index = i;
                o.midi = supports_midi;
                const size_t W = sizeof(std::max_align_t);
                const size_t words = (seq_capacity_hint + W - 1) / W;
                o.buf.assign(words, {});
                const uint32_t buf_bytes = static_cast<uint32_t>(o.buf.size() * sizeof(std::max_align_t));
                o.seq = reinterpret_cast<LV2_Atom_Sequence *>(o.buf.data());
                const uint32_t body_capacity =
                    (buf_bytes > sizeof(LV2_Atom)) ? (buf_bytes - static_cast<uint32_t>(sizeof(LV2_Atom))) : 0u;
                o.seq->atom.type = urids.atom_Sequence;
                o.seq->atom.size = body_capacity;
                auto *body = reinterpret_cast<LV2_Atom_Sequence_Body *>(LV2_ATOM_BODY(&o.seq->atom));
                body->unit = urids.atom_FrameTime;
                body->pad = 0;
                atom_outputs.push_back(std::move(o));
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(midi_in_mutex);
        midi_in_queues.assign(atom_inputs.size(), {});
    }
    {
        std::lock_guard<std::mutex> lock(midi_out_mutex);
        midi_out_queues.assign(atom_outputs.size(), {});
    }

    // Separate input and output audio buffers (safe even for lv2:inPlaceBroken plugins)
    audio_in_buffers.assign(num_audio_in, std::vector<float>(static_cast<size_t>(max_frames), 0.0f));
    audio_out_buffers.assign(num_audio_out, std::vector<float>(static_cast<size_t>(max_frames), 0.0f));
    audio_in_ptrs.assign(num_audio_in, nullptr);
    audio_out_ptrs.assign(num_audio_out, nullptr);
    for (uint32_t c = 0; c < num_audio_in; ++c) {
        audio_in_ptrs[c] = audio_in_buffers[c].data();
    }
    for (uint32_t c = 0; c < num_audio_out; ++c) {
        audio_out_ptrs[c] = audio_out_buffers[c].data();
    }

    // Pass 2: connect audio, CV, and atom ports
    uint32_t in_idx = 0;
    uint32_t out_idx = 0;
    for (uint32_t i = 0; i < num_ports; ++i) {
        const LilvPort *cport = lilv_plugin_get_port_by_index(plugin, i);
        const bool is_audio = lilv_port_is_a(plugin, cport, AUDIO);
        const bool is_cv = lilv_port_is_a(plugin, cport, CV);
        const bool is_input = lilv_port_is_a(plugin, cport, INPUT);
        const bool is_output = lilv_port_is_a(plugin, cport, OUTPUT);

        if (is_audio && is_input) {
            float *buf = (in_idx < audio_in_ptrs.size()) ? audio_in_ptrs[in_idx] : nullptr;
            port_buffers[i] = buf;
            lilv_instance_connect_port(inst, i, buf);
            ++in_idx;
            continue;
        }
        if (is_audio && is_output) {
            float *buf = (out_idx < audio_out_ptrs.size()) ? audio_out_ptrs[out_idx] : nullptr;
            port_buffers[i] = buf;
            lilv_instance_connect_port(inst, i, buf);
            ++out_idx;
            continue;
        }
        if (is_cv) {
            float *buf = new float[static_cast<size_t>(max_frames)]();
            cv_heap[i] = buf;
            port_buffers[i] = buf;
            lilv_instance_connect_port(inst, i, buf);
            continue;
        }
        for (auto &a : atom_inputs) {
            if (a.index == i) {
                lilv_instance_connect_port(inst, i, a.seq);
            }
        }
        for (auto &o : atom_outputs) {
            if (o.index == i) {
                lilv_instance_connect_port(inst, i, o.seq);
            }
        }
    }

    // Pass 3: collect control metadata & symbol map
    LilvNode *units_unit_uri = lilv_new_uri(world, LV2_UNITS__unit);
    LilvNode *log_uri = lilv_new_uri(world, LV2_PORT_PROPS__logarithmic);
    LilvNode *int_uri = lilv_new_uri(world, LV2_CORE__integer);
    LilvNode *enum_uri = lilv_new_uri(world, LV2_CORE__enumeration);
    LilvNode *toggle_uri = lilv_new_uri(world, LV2_CORE__toggled);

    for (uint32_t i = 0; i < num_ports; ++i) {
        const LilvPort *port = lilv_plugin_get_port_by_index(plugin, i);
        const std::string sym = port_symbol(port);
        if (!sym.empty()) {
            symbol_to_index[sym] = i;
        }

        if (!lilv_port_is_a(plugin, port, CONTROL)) {
            continue;
        }
        const bool is_input = lilv_port_is_a(plugin, port, INPUT);
        const bool is_output = lilv_port_is_a(plugin, port, OUTPUT);

        std::string name;
        LilvNode *node_name = lilv_port_get_name(plugin, port);
        if (node_name) {
            name = to_string_safe(lilv_node_as_string(node_name));
            lilv_node_free(node_name);
        }

        float def = 0.0f;
        float min_val = 0.0f;
        float max_val = 1.0f;
        LilvNode *def_node = nullptr;
        LilvNode *min_node = nullptr;
        LilvNode *max_node = nullptr;
        lilv_port_get_range(plugin, port, &def_node, &min_node, &max_node);
        if (def_node) {
            def = lilv_node_as_float(def_node);
            lilv_node_free(def_node);
        }
        if (min_node) {
            min_val = lilv_node_as_float(min_node);
            lilv_node_free(min_node);
        }
        if (max_node) {
            max_val = lilv_node_as_float(max_node);
            lilv_node_free(max_node);
        }

        std::string unit;
        if (units_unit_uri) {
            LilvNodes *unit_values = lilv_port_get_value(plugin, port, units_unit_uri);
            if (unit_values) {
                LILV_FOREACH(nodes, it, unit_values) {
                    const LilvNode *uv = lilv_nodes_get(unit_values, it);
                    if (uv && lilv_node_is_uri(uv)) {
                        unit = to_string_safe(lilv_node_as_uri(uv));
                        if (unit.rfind(LV2_UNITS_PREFIX, 0) == 0) {
                            unit = unit.substr(std::strlen(LV2_UNITS_PREFIX));
                        }
                        break;
                    }
                }
                lilv_nodes_free(unit_values);
            }
        }

        LilvNodes *props = lilv_port_get_properties(plugin, port);
        const bool is_logarithmic = props && log_uri && lilv_nodes_contains(props, log_uri);
        const bool is_integer = props && int_uri && lilv_nodes_contains(props, int_uri);
        const bool is_enum = props && enum_uri && lilv_nodes_contains(props, enum_uri);
        const bool is_toggle = props && toggle_uri && lilv_nodes_contains(props, toggle_uri);
        if (props) {
            lilv_nodes_free(props);
        }

        std::vector<std::pair<std::string, float>> choices;
        LilvScalePoints *sps = lilv_port_get_scale_points(plugin, port);
        if (sps) {
            LILV_FOREACH(scale_points, it, sps) {
                const LilvScalePoint *sp = lilv_scale_points_get(sps, it);
                const LilvNode *lab = lilv_scale_point_get_label(sp);
                const LilvNode *val = lilv_scale_point_get_value(sp);
                if (lab && val) {
                    choices.emplace_back(to_string_safe(lilv_node_as_string(lab)), lilv_node_as_float(val));
                }
            }
            lilv_scale_points_free(sps);
        }

        Lv2Control ctrl{};
        ctrl.port_index = i;
        ctrl.symbol = sym;
        ctrl.name = name;
        ctrl.unit = unit;
        ctrl.def = def;
        ctrl.min = min_val;
        ctrl.max = max_val;
        ctrl.logarithmic = is_logarithmic;
        ctrl.integer = is_integer;
        ctrl.enumeration = is_enum;
        ctrl.toggle = is_toggle;
        ctrl.choices = std::move(choices);

        if (is_input) {
            control_inputs.push_back(ctrl);
        }
        if (is_output) {
            control_outputs.push_back(std::move(ctrl));
        }
    }

    if (units_unit_uri) {
        lilv_node_free(units_unit_uri);
    }
    if (log_uri) {
        lilv_node_free(log_uri);
    }
    if (int_uri) {
        lilv_node_free(int_uri);
    }
    if (enum_uri) {
        lilv_node_free(enum_uri);
    }
    if (toggle_uri) {
        lilv_node_free(toggle_uri);
    }

    return true;
}

bool Lv2Host::activate() {
    if (!inst) {
        return false;
    }
    if (!active) {
        lilv_instance_activate(inst);
        active = true;
    }
    return true;
}

void Lv2Host::deactivate() {
    if (inst && active) {
        lilv_instance_deactivate(inst);
        active = false;
    }
}

int32_t Lv2Host::perform(int32_t p_frames) {
    if (!inst || p_frames <= 0) {
        return 0;
    }
    const int32_t frames = std::min(p_frames, max_frames);

    rt_deliver_worker_responses();

    // 1) Forge incoming MIDI into atom sequence input ports
    for (size_t i = 0; i < atom_inputs.size(); ++i) {
        AtomIn &atom_input = atom_inputs[i];
        if (!atom_input.midi) {
            continue;
        }
        const uint32_t bytes = static_cast<uint32_t>(atom_input.buf.size() * sizeof(std::max_align_t));
        lv2_atom_forge_set_buffer(&atom_input.forge, reinterpret_cast<uint8_t *>(atom_input.buf.data()), bytes);
        LV2_Atom_Forge_Frame seq_frame;
        lv2_atom_forge_sequence_head(&atom_input.forge, &seq_frame, urids.atom_FrameTime);

        std::deque<AudioPluginHostMidiEvent> local_events;
        {
            std::lock_guard<std::mutex> lock(midi_in_mutex);
            if (i < midi_in_queues.size()) {
                local_events.swap(midi_in_queues[i]);
            }
        }
        for (const auto &ev : local_events) {
            const int32_t ev_frame = std::clamp<int32_t>(ev.frame, 0, frames - 1);
            const uint32_t ev_size = static_cast<uint32_t>(std::clamp<int32_t>(ev.size, 1, 3));
            lv2_atom_forge_frame_time(&atom_input.forge, ev_frame);
            lv2_atom_forge_atom(&atom_input.forge, ev_size, urids.midi_MidiEvent);
            lv2_atom_forge_write(&atom_input.forge, ev.data, ev_size);
        }

        lv2_atom_forge_pop(&atom_input.forge, &seq_frame);
        atom_input.seq = reinterpret_cast<LV2_Atom_Sequence *>(atom_input.buf.data());
    }

    // 2) Reset atom output sequences to full capacity
    for (auto &atom_output : atom_outputs) {
        if (!atom_output.midi) {
            continue;
        }
        const uint32_t buf_bytes = static_cast<uint32_t>(atom_output.buf.size() * sizeof(std::max_align_t));
        const uint32_t body_capacity =
            (buf_bytes > sizeof(LV2_Atom)) ? (buf_bytes - static_cast<uint32_t>(sizeof(LV2_Atom))) : 0u;
        atom_output.seq->atom.type = urids.atom_Sequence;
        atom_output.seq->atom.size = body_capacity;
        std::memset(LV2_ATOM_BODY(&atom_output.seq->atom), 0, body_capacity);
        auto *body = reinterpret_cast<LV2_Atom_Sequence_Body *>(LV2_ATOM_BODY(&atom_output.seq->atom));
        body->unit = urids.atom_FrameTime;
        body->pad = 0;
    }

    // 3) Run LV2 DSP
    lilv_instance_run(inst, static_cast<uint32_t>(frames));

    // 4) Collect outgoing MIDI events
    for (size_t i = 0; i < atom_outputs.size(); ++i) {
        AtomOut &atom_output = atom_outputs[i];
        if (!atom_output.midi || !atom_output.seq) {
            continue;
        }
        auto *out_seq = atom_output.seq;
        if (out_seq->atom.size <= sizeof(LV2_Atom_Sequence_Body)) {
            continue;
        }
        std::lock_guard<std::mutex> lock(midi_out_mutex);
        if (i >= midi_out_queues.size()) {
            continue;
        }
        LV2_ATOM_SEQUENCE_FOREACH(out_seq, ev) {
            if (ev->body.type != urids.midi_MidiEvent) {
                continue;
            }
            const auto *body = reinterpret_cast<const uint8_t *>(LV2_ATOM_BODY(&ev->body));
            if (!body || ev->body.size == 0) {
                continue;
            }
            AudioPluginHostMidiEvent midi_event{};
            midi_event.frame = static_cast<int32_t>(ev->time.frames);
            midi_event.size = static_cast<int32_t>(std::min<uint32_t>(ev->body.size, 3u));
            for (int32_t j = 0; j < midi_event.size; ++j) {
                midi_event.data[j] = body[j];
            }
            midi_out_queues[i].push_back(midi_event);
        }
    }

    non_rt_do_worker_requests();
    return frames;
}

int32_t Lv2Host::get_input_channel_count() const {
    return static_cast<int32_t>(num_audio_in);
}

int32_t Lv2Host::get_output_channel_count() const {
    return static_cast<int32_t>(num_audio_out);
}

float *Lv2Host::get_input_channel_buffer(int32_t p_channel) {
    if (p_channel < 0 || static_cast<size_t>(p_channel) >= audio_in_ptrs.size()) {
        return nullptr;
    }
    return audio_in_ptrs[static_cast<size_t>(p_channel)];
}

float *Lv2Host::get_output_channel_buffer(int32_t p_channel) {
    if (p_channel < 0 || static_cast<size_t>(p_channel) >= audio_out_ptrs.size()) {
        return nullptr;
    }
    return audio_out_ptrs[static_cast<size_t>(p_channel)];
}

int32_t Lv2Host::get_input_midi_count() const {
    return static_cast<int32_t>(atom_inputs.size());
}

int32_t Lv2Host::get_output_midi_count() const {
    return static_cast<int32_t>(atom_outputs.size());
}

void Lv2Host::write_midi_in(int32_t p_bus, const AudioPluginHostMidiEvent &p_event) {
    std::lock_guard<std::mutex> lock(midi_in_mutex);
    if (p_bus < 0 || static_cast<size_t>(p_bus) >= midi_in_queues.size()) {
        return;
    }
    midi_in_queues[static_cast<size_t>(p_bus)].push_back(p_event);
}

bool Lv2Host::read_midi_out(int32_t p_bus, AudioPluginHostMidiEvent &p_event) {
    std::lock_guard<std::mutex> lock(midi_out_mutex);
    if (p_bus < 0 || static_cast<size_t>(p_bus) >= midi_out_queues.size()) {
        return false;
    }
    auto &q = midi_out_queues[static_cast<size_t>(p_bus)];
    if (q.empty()) {
        return false;
    }
    p_event = q.front();
    q.pop_front();
    return true;
}

int32_t Lv2Host::get_input_parameter_count() const {
    return static_cast<int32_t>(control_inputs.size());
}

int32_t Lv2Host::get_output_parameter_count() const {
    return static_cast<int32_t>(control_outputs.size());
}

bool Lv2Host::fill_parameter_info(const Lv2Control &ctrl, int32_t index, bool is_output,
                                  AudioPluginHostParamInfo *out_info) {
    if (!out_info) {
        return false;
    }
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->index = index;
    out_info->id = ctrl.port_index;
    out_info->symbol = dup_cstr(ctrl.symbol);
    out_info->name = dup_cstr(ctrl.name);
    out_info->module = dup_cstr("");
    out_info->unit = dup_cstr(ctrl.unit);
    out_info->min_value = ctrl.min;
    out_info->max_value = ctrl.max;
    out_info->default_value = ctrl.def;

    uint32_t flags = is_output ? AUDIO_PLUGIN_HOST_PARAM_FLAG_READ_ONLY : AUDIO_PLUGIN_HOST_PARAM_FLAG_AUTOMATABLE;
    if (ctrl.logarithmic) {
        flags |= AUDIO_PLUGIN_HOST_PARAM_FLAG_LOGARITHMIC;
    }
    if (ctrl.integer) {
        flags |= AUDIO_PLUGIN_HOST_PARAM_FLAG_STEPPED;
    }
    if (ctrl.enumeration) {
        flags |= AUDIO_PLUGIN_HOST_PARAM_FLAG_ENUMERATION;
    }
    if (ctrl.toggle) {
        flags |= AUDIO_PLUGIN_HOST_PARAM_FLAG_TOGGLE;
    }
    out_info->flags = flags;

    if (ctrl.toggle) {
        out_info->step_count = 1;
    } else if (ctrl.enumeration && ctrl.choices.size() > 1) {
        out_info->step_count = static_cast<int32_t>(ctrl.choices.size() - 1);
    } else if (ctrl.integer && ctrl.max > ctrl.min) {
        out_info->step_count = static_cast<int32_t>(std::lround(ctrl.max - ctrl.min));
    } else {
        out_info->step_count = 0;
    }

    if (!ctrl.choices.empty()) {
        out_info->choice_count = ctrl.choices.size();
        out_info->choices = static_cast<AudioPluginHostParamChoice *>(
            std::calloc(ctrl.choices.size(), sizeof(AudioPluginHostParamChoice)));
        if (out_info->choices) {
            for (size_t i = 0; i < ctrl.choices.size(); ++i) {
                out_info->choices[i].label = dup_cstr(ctrl.choices[i].first);
                out_info->choices[i].value = ctrl.choices[i].second;
            }
        } else {
            out_info->choice_count = 0;
        }
    }
    return true;
}

bool Lv2Host::get_input_parameter_info(int32_t p_index, AudioPluginHostParamInfo *out_info) const {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_inputs.size()) {
        return false;
    }
    return fill_parameter_info(control_inputs[static_cast<size_t>(p_index)], p_index, false, out_info);
}

bool Lv2Host::get_output_parameter_info(int32_t p_index, AudioPluginHostParamInfo *out_info) const {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_outputs.size()) {
        return false;
    }
    return fill_parameter_info(control_outputs[static_cast<size_t>(p_index)], p_index, true, out_info);
}

void Lv2Host::free_parameter_info(AudioPluginHostParamInfo *info) {
    if (!info) {
        return;
    }
    std::free(const_cast<char *>(info->symbol));
    std::free(const_cast<char *>(info->name));
    std::free(const_cast<char *>(info->module));
    std::free(const_cast<char *>(info->unit));
    if (info->choices) {
        for (size_t i = 0; i < info->choice_count; ++i) {
            std::free(const_cast<char *>(info->choices[i].label));
        }
        std::free(info->choices);
    }
    std::memset(info, 0, sizeof(*info));
}

float Lv2Host::get_input_parameter_value(int32_t p_index) const {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_inputs.size()) {
        return 0.0f;
    }
    const uint32_t port_idx = control_inputs[static_cast<size_t>(p_index)].port_index;
    return (port_idx < port_buffers.size() && port_buffers[port_idx]) ? *port_buffers[port_idx] : 0.0f;
}

void Lv2Host::set_input_parameter_value(int32_t p_index, float p_value) {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_inputs.size()) {
        return;
    }
    const uint32_t port_idx = control_inputs[static_cast<size_t>(p_index)].port_index;
    if (port_idx < port_buffers.size() && port_buffers[port_idx]) {
        *port_buffers[port_idx] = p_value;
    }
}

float Lv2Host::get_output_parameter_value(int32_t p_index) const {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_outputs.size()) {
        return 0.0f;
    }
    const uint32_t port_idx = control_outputs[static_cast<size_t>(p_index)].port_index;
    return (port_idx < port_buffers.size() && port_buffers[port_idx]) ? *port_buffers[port_idx] : 0.0f;
}

void Lv2Host::set_output_parameter_value(int32_t p_index, float p_value) {
    if (p_index < 0 || static_cast<size_t>(p_index) >= control_outputs.size()) {
        return;
    }
    const uint32_t port_idx = control_outputs[static_cast<size_t>(p_index)].port_index;
    if (port_idx < port_buffers.size() && port_buffers[port_idx]) {
        *port_buffers[port_idx] = p_value;
    }
}

std::vector<std::string> Lv2Host::get_presets() const {
    std::vector<std::string> result;
    if (!plugin || !world || !PRESETS) {
        return result;
    }
    LilvNodes *presets = lilv_plugin_get_related(plugin, PRESETS);
    if (!presets) {
        return result;
    }
    LILV_FOREACH(nodes, i, presets) {
        const LilvNode *preset_node = lilv_nodes_get(presets, i);
        lilv_world_load_resource(world, preset_node);
        LilvState *st = lilv_state_new_from_world(world, const_cast<LV2_URID_Map *>(&map), preset_node);
        if (!st) {
            continue;
        }
        const char *label = lilv_state_get_label(st);
        result.emplace_back(label ? label : "");
        lilv_state_free(st);
    }
    lilv_nodes_free(presets);
    return result;
}

bool Lv2Host::load_preset(const std::string &preset) {
    if (!plugin || !inst || !world || !PRESETS) {
        return false;
    }
    bool loaded = false;
    LilvNodes *presets = lilv_plugin_get_related(plugin, PRESETS);
    if (!presets) {
        return false;
    }
    LILV_FOREACH(nodes, i, presets) {
        const LilvNode *preset_node = lilv_nodes_get(presets, i);
        lilv_world_load_resource(world, preset_node);
        LilvState *st = lilv_state_new_from_world(world, &map, preset_node);
        if (!st) {
            continue;
        }
        const char *label = lilv_state_get_label(st);
        if (label && preset == label) {
            lilv_state_restore(st, inst, &Lv2Host::s_set_port_value, this, 0, features);
            loaded = true;
        }
        lilv_state_free(st);
        if (loaded) {
            break;
        }
    }
    lilv_nodes_free(presets);
    return loaded;
}

void Lv2Host::dump_info() const {
    if (!plugin) {
        return;
    }
    LilvNode *name_node = lilv_plugin_get_name(plugin);
    std::cout << "LV2 Plugin: " << cstr_or(name_node ? lilv_node_as_string(name_node) : nullptr, "(unknown)") << "\n";
    if (name_node) {
        lilv_node_free(name_node);
    }
    const LilvNode *uri_node = lilv_plugin_get_uri(plugin);
    std::cout << "  URI: " << cstr_or(uri_node ? lilv_node_as_string(uri_node) : nullptr, "(unknown)") << "\n";
    std::cout << "  Audio Input Channels: " << num_audio_in << ", Audio Output Channels: " << num_audio_out << "\n";
    std::cout << "  Atom Input Ports: " << atom_inputs.size() << ", Atom Output Ports: " << atom_outputs.size() << "\n";
    std::cout << "  Control Ports: " << control_inputs.size() << " input, " << control_outputs.size() << " output\n";
}

// Worker plumbing
void Lv2Host::rt_deliver_worker_responses() {
    if (!worker.iface || !worker.handle) {
        return;
    }
    for (auto &r : worker.responses) {
        worker.iface->work_response(worker.handle, static_cast<uint32_t>(r.size()), r.data());
    }
    worker.responses.clear();
    if (worker.iface->end_run) {
        worker.iface->end_run(worker.handle);
    }
}

void Lv2Host::non_rt_do_worker_requests() {
    if (!worker.iface || !worker.handle) {
        return;
    }
    for (auto &q : worker.requests) {
        worker.iface->work(worker.handle, &Lv2Host::s_worker_respond, &worker, static_cast<uint32_t>(q.size()),
                           q.data());
    }
    worker.requests.clear();
}

LV2_Worker_Status Lv2Host::s_schedule_work(LV2_Worker_Schedule_Handle h, uint32_t size, const void *data) {
    auto *ws = static_cast<WorkerState *>(h);
    const auto *b = static_cast<const uint8_t *>(data);
    ws->requests.emplace_back(b, b + size);
    return LV2_WORKER_SUCCESS;
}

LV2_Worker_Status Lv2Host::s_worker_respond(LV2_Worker_Respond_Handle h, uint32_t size, const void *data) {
    auto *ws = static_cast<WorkerState *>(h);
    const auto *b = static_cast<const uint8_t *>(data);
    ws->responses.emplace_back(b, b + size);
    return LV2_WORKER_SUCCESS;
}

// URID map/unmap
LV2_URID Lv2Host::s_map_cb(LV2_URID_Map_Handle h, const char *uri) {
    return static_cast<Lv2Host *>(h)->map_uri(uri);
}

const char *Lv2Host::s_unmap_cb(LV2_URID_Unmap_Handle h, LV2_URID urid) {
    auto *self = static_cast<Lv2Host *>(h);
    auto it = self->rev.find(urid);
    return (it != self->rev.end()) ? it->second.c_str() : "";
}

LV2_URID Lv2Host::map_uri(const char *uri) {
    if (!uri) {
        return 0;
    }
    auto it = dict.find(uri);
    if (it != dict.end()) {
        return it->second;
    }
    LV2_URID id = next_urid++;
    const std::string key = to_string_safe(uri);
    dict.emplace(key, id);
    rev.emplace(id, key);
    return id;
}

void Lv2Host::premap_common_uris() {
    urids.atom_Int = map_uri(LV2_ATOM__Int);
    urids.atom_Float = map_uri(LV2_ATOM__Float);
    urids.param_sr = map_uri(LV2_PARAMETERS__sampleRate);
    urids.buf_nom = map_uri(LV2_BUF_SIZE__nominalBlockLength);
    urids.buf_min = map_uri(LV2_BUF_SIZE__minBlockLength);
    urids.buf_max = map_uri(LV2_BUF_SIZE__maxBlockLength);
    urids.buf_seq = map_uri(LV2_BUF_SIZE__sequenceSize);
    urids.atom_Sequence = map_uri(LV2_ATOM__Sequence);
    urids.atom_FrameTime = map_uri(LV2_ATOM__frameTime);
    urids.midi_MidiEvent = map_uri(LV2_MIDI__MidiEvent);
    urids.log_Error = map_uri(LV2_LOG__Error);
    urids.log_Warning = map_uri(LV2_LOG__Warning);
    urids.log_Note = map_uri(LV2_LOG__Note);
#ifdef LV2_LOG__Trace
    urids.log_Trace = map_uri(LV2_LOG__Trace);
#endif
}

void Lv2Host::rebuild_options(int32_t p_frames) {
    sr_f = static_cast<float>(sr);
    nom = min_blk = max_blk = static_cast<uint32_t>(p_frames);
    seq = seq_bytes;
    opts[0] = {LV2_OPTIONS_INSTANCE, 0, urids.param_sr, sizeof(sr_f), urids.atom_Float, &sr_f};
    opts[1] = {LV2_OPTIONS_INSTANCE, 0, urids.buf_nom, sizeof(nom), urids.atom_Int, &nom};
    opts[2] = {LV2_OPTIONS_INSTANCE, 0, urids.buf_min, sizeof(min_blk), urids.atom_Int, &min_blk};
    opts[3] = {LV2_OPTIONS_INSTANCE, 0, urids.buf_max, sizeof(max_blk), urids.atom_Int, &max_blk};
    opts[4] = {LV2_OPTIONS_INSTANCE, 0, urids.buf_seq, sizeof(seq), urids.atom_Int, &seq};
    std::memset(&opts[5], 0, sizeof(opts[5]));
    feat_opts.URI = LV2_OPTIONS__options;
    feat_opts.data = opts;
}

// lv2:log
int Lv2Host::s_log_printf(LV2_Log_Handle h, LV2_URID type, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = s_log_vprintf(h, type, fmt, ap);
    va_end(ap);
    return r;
}

int Lv2Host::s_log_vprintf(LV2_Log_Handle h, LV2_URID type, const char *fmt, va_list ap) {
    auto *self = static_cast<Lv2Host *>(h);
    const char *tag = "LOG";
    FILE *out = stdout;
    if (type == self->urids.log_Error) {
        tag = "ERROR";
        out = stderr;
    } else if (type == self->urids.log_Warning) {
        tag = "WARN";
        out = stderr;
    } else if (type == self->urids.log_Trace) {
        tag = "TRACE";
        out = stdout;
    } else if (type == self->urids.log_Note) {
        tag = "NOTE";
        out = stdout;
    }
    std::fputs("[lv2:", out);
    std::fputs(tag, out);
    std::fputs("] ", out);
    std::vfprintf(out, fmt, ap);
    std::fputc('\n', out);
    return 0;
}

// lv2:state helpers
char *Lv2Host::s_state_abs_path(LV2_State_Map_Path_Handle, const char *p) {
    if (!p || !*p) {
        return dup_cstr("");
    }
    if (p[0] == '/' || (std::strlen(p) > 1 && p[1] == ':')) {
        return dup_cstr(p);
    }
    return dup_cstr(std::string("/tmp/") + p);
}

char *Lv2Host::s_state_abspath_to_abstract(LV2_State_Map_Path_Handle, const char *abs) {
    return dup_cstr((!abs || !*abs) ? "" : abs);
}

char *Lv2Host::s_state_make_path(LV2_State_Make_Path_Handle, const char *leaf) {
    return dup_cstr(std::string("/tmp/") + (leaf ? leaf : ""));
}

void Lv2Host::s_state_free_path(LV2_State_Free_Path_Handle, char *p) {
    std::free(p);
}

void Lv2Host::s_set_port_value(const char *port_symbol, void *user_data, const void *value, uint32_t size,
                               uint32_t type_urid) {
    auto *self = static_cast<Lv2Host *>(user_data);
    if (self) {
        self->set_port_value_impl(port_symbol, value, size, type_urid);
    }
}

void Lv2Host::set_port_value_impl(const char *port_symbol, const void *value, uint32_t size, uint32_t type_urid) {
    const uint32_t port_index = lookup_port_index_by_symbol(port_symbol);
    if (port_index == UINT32_MAX || !plugin) {
        return;
    }
    const LilvPort *cport = lilv_plugin_get_port_by_index(plugin, port_index);
    if (!lilv_port_is_a(plugin, cport, CONTROL)) {
        return;
    }

    float v = 0.0f;
    if (size == sizeof(float) && (type_urid == urids.atom_Float || type_urid == 0)) {
        std::memcpy(&v, value, sizeof(float));
    } else if (size == sizeof(int32_t) && (type_urid == urids.atom_Int || type_urid == 0)) {
        int32_t iv = 0;
        std::memcpy(&iv, value, sizeof(int32_t));
        v = static_cast<float>(iv);
    } else {
        return;
    }

    if (port_index < port_buffers.size() && port_buffers[port_index]) {
        *port_buffers[port_index] = v;
    }
}

} // namespace lv2_backend
