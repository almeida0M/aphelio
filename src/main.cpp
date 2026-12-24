#include "core/thread_pool.hpp"
#include "math/vec3.hpp"
#include "render/camera.hpp"
#include "render/framebuffer.hpp"
#include "render/input.hpp"
#include "render/terminal.hpp"
#include "scene/blackhole.hpp"
#include "scene/mandelbulb.hpp"
#include "scene/sdf.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>

namespace {

using aphelio::math::Vec3;

enum class SceneKind {
    BlackHole,
    Mandelbulb,
    Basic,
};

struct CliOptions {
    SceneKind scene = SceneKind::BlackHole;
    std::size_t max_frames = 0;  // 0 = run until quit
    std::size_t threads = 0;     // 0 = auto (hardware_concurrency)
    float quality = 1.0f;        // [0.35, 1.5]
    std::size_t cols = 0;        // 0 = auto terminal width
    std::size_t rows = 0;        // 0 = auto terminal height
    bool bench = false;          // Disable FPS cap and print timing summary
};

struct OrbitCamera {
    float yaw = 0.25f;
    float pitch = 0.14f;
    float distance = 10.5f;
    bool auto_orbit = true;

    void reset(SceneKind scene) noexcept {
        if (scene == SceneKind::BlackHole) {
            yaw = 0.25f;
            pitch = 0.14f;
            distance = 10.5f;
        } else if (scene == SceneKind::Mandelbulb) {
            yaw = 0.45f;
            pitch = 0.25f;
            distance = 2.65f;
        } else {
            yaw = 0.45f;
            pitch = 0.25f;
            distance = 4.1f;
        }
        auto_orbit = true;
    }

    [[nodiscard]] float min_distance(SceneKind scene) const noexcept {
        return scene == SceneKind::BlackHole ? 3.2f : 1.35f;
    }

    [[nodiscard]] float max_distance(SceneKind scene) const noexcept {
        return scene == SceneKind::BlackHole ? 22.0f : 8.0f;
    }

    [[nodiscard]] float zoom_step(SceneKind scene) const noexcept {
        return scene == SceneKind::BlackHole ? 0.65f : 0.18f;
    }

    [[nodiscard]] Vec3 position() const noexcept {
        const float cp = std::cos(pitch);
        return {
            distance * cp * std::sin(yaw),
            distance * std::sin(pitch),
            distance * cp * std::cos(yaw),
        };
    }
};

volatile std::sig_atomic_t g_running = 1;

void handle_signal(int) {
    g_running = 0;
}

void print_help(const char* argv0) {
    std::fprintf(
        stderr,
        "Usage: %s [options]\n"
        "  --scene <blackhole|mandelbulb|basic>  Scene to render (default: blackhole)\n"
        "  --threads <N>                         Worker threads (default: auto)\n"
        "  --quality <0.35..1.5>                 Step/detail multiplier (default: 1.0)\n"
        "  --cols <N> --rows <N>                 Override viewport size in terminal cells\n"
        "  --frames <N>                          Stop after N frames\n"
        "  --bench                               Uncapped timing run, prints summary to stderr\n"
        "  --help                                Show this help\n",
        argv0
    );
}

CliOptions parse_cli(int argc, char* argv[], bool& should_exit) {
    CliOptions opts;
    should_exit = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
            print_help(argv[0]);
            should_exit = true;
            return opts;
        } else if (arg == "--frames" && i + 1 < argc) {
            const long parsed = std::strtol(argv[++i], nullptr, 10);
            if (parsed > 0) {
                opts.max_frames = static_cast<std::size_t>(parsed);
            }
        } else if (arg == "--threads" && i + 1 < argc) {
            const long parsed = std::strtol(argv[++i], nullptr, 10);
            if (parsed > 0) {
                opts.threads = static_cast<std::size_t>(parsed);
            }
        } else if (arg == "--quality" && i + 1 < argc) {
            const float parsed = std::strtof(argv[++i], nullptr);
            opts.quality = std::clamp(parsed, 0.35f, 1.5f);
        } else if (arg == "--cols" && i + 1 < argc) {
            const long parsed = std::strtol(argv[++i], nullptr, 10);
            if (parsed >= 16) {
                opts.cols = static_cast<std::size_t>(parsed);
            }
        } else if (arg == "--rows" && i + 1 < argc) {
            const long parsed = std::strtol(argv[++i], nullptr, 10);
            if (parsed >= 8) {
                opts.rows = static_cast<std::size_t>(parsed);
            }
        } else if (arg == "--bench") {
            opts.bench = true;
        } else if (arg == "--scene" && i + 1 < argc) {
            const std::string_view name(argv[++i]);
            if (name == "blackhole") {
                opts.scene = SceneKind::BlackHole;
            } else if (name == "mandelbulb") {
                opts.scene = SceneKind::Mandelbulb;
            } else if (name == "basic") {
                opts.scene = SceneKind::Basic;
            }
        }
    }
    return opts;
}

aphelio::render::ColorRGB to_rgb8(const Vec3& linear, bool tonemap = false) noexcept {
    Vec3 mapped = linear;
    if (tonemap) {
        mapped = {
            linear.x / (1.0f + linear.x),
            linear.y / (1.0f + linear.y),
            linear.z / (1.0f + linear.z),
        };
    }
    const Vec3 c = aphelio::math::clamp01(mapped);
    return {
        static_cast<std::uint8_t>(std::sqrt(c.x) * 255.0f),
        static_cast<std::uint8_t>(std::sqrt(c.y) * 255.0f),
        static_cast<std::uint8_t>(std::sqrt(c.z) * 255.0f),
    };
}

Vec3 shade_background(const Vec3& dir) noexcept {
    const float h = std::clamp(dir.y * 0.5f + 0.5f, 0.0f, 1.0f);
    const Vec3 bottom{0.015f, 0.015f, 0.04f};
    const Vec3 top{0.04f, 0.06f, 0.14f};
    return bottom * (1.0f - h) + top * h;
}

Vec3 fractal_palette(float t) noexcept {
    constexpr float kTau = 6.2831853f;
    return {
        0.52f + 0.45f * std::cos(kTau * (t + 0.02f)),
        0.50f + 0.42f * std::cos(kTau * (t + 0.18f)),
        0.58f + 0.40f * std::cos(kTau * (t + 0.42f)),
    };
}

void apply_input(aphelio::render::TerminalInput& input, OrbitCamera& orbit, SceneKind scene) {
    using aphelio::render::InputAction;

    for (int i = 0; i < 8; ++i) {
        const InputAction action = input.poll();
        if (action == InputAction::None) {
            break;
        }
        switch (action) {
            case InputAction::RotateLeft:
                orbit.yaw -= 0.12f;
                orbit.auto_orbit = false;
                break;
            case InputAction::RotateRight:
                orbit.yaw += 0.12f;
                orbit.auto_orbit = false;
                break;
            case InputAction::RotateUp:
                orbit.pitch = std::clamp(orbit.pitch + 0.10f, -1.35f, 1.35f);
                orbit.auto_orbit = false;
                break;
            case InputAction::RotateDown:
                orbit.pitch = std::clamp(orbit.pitch - 0.10f, -1.35f, 1.35f);
                orbit.auto_orbit = false;
                break;
            case InputAction::ZoomIn:
                orbit.distance = std::clamp(
                    orbit.distance - orbit.zoom_step(scene),
                    orbit.min_distance(scene),
                    orbit.max_distance(scene)
                );
                break;
            case InputAction::ZoomOut:
                orbit.distance = std::clamp(
                    orbit.distance + orbit.zoom_step(scene),
                    orbit.min_distance(scene),
                    orbit.max_distance(scene)
                );
                break;
            case InputAction::ToggleAutoOrbit:
                orbit.auto_orbit = !orbit.auto_orbit;
                break;
            case InputAction::ResetCamera:
                orbit.reset(scene);
                break;
            case InputAction::Quit:
                g_running = 0;
                return;
            case InputAction::None:
                break;
        }
    }
}

void render_blackhole(
    aphelio::render::Framebuffer& fb,
    const aphelio::render::Camera& camera,
    float t,
    float quality,
    aphelio::core::ThreadPool& pool
) {
    const std::size_t w = fb.width();
    const std::size_t h = fb.height();
    if (w == 0 || h == 0) {
        return;
    }

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    aphelio::scene::BlackHoleParams params{};
    params.max_steps = std::max(32, static_cast<int>(96.0f * quality));

    pool.parallel_for(0, h, [&](std::size_t py) {
        const float ndc_y = 1.0f - 2.0f * (static_cast<float>(py) + 0.5f) / static_cast<float>(h);

        for (std::size_t px = 0; px < w; ++px) {
            const float ndc_x = (2.0f * (static_cast<float>(px) + 0.5f) / static_cast<float>(w) - 1.0f) * aspect;
            const auto ray = camera.generate_ray(ndc_x, ndc_y);
            const Vec3 color = aphelio::scene::trace_blackhole_ray(ray, t, params);
            fb.set_pixel(px, py, to_rgb8(color, /*tonemap=*/true));
        }
    });
}

void render_mandelbulb(
    aphelio::render::Framebuffer& fb,
    const aphelio::render::Camera& camera,
    float quality,
    aphelio::core::ThreadPool& pool
) {
    const int max_steps = std::max(24, static_cast<int>(48.0f * quality));
    constexpr float kHitEpsilon = 0.0045f;
    constexpr float kMaxDist = 8.0f;
    const int fractal_iters = std::clamp(static_cast<int>(std::lround(7.0f * quality)), 4, 12);

    const std::size_t w = fb.width();
    const std::size_t h = fb.height();
    if (w == 0 || h == 0) {
        return;
    }

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const Vec3 light_dir = Vec3{0.6f, 0.8f, 0.45f}.normalized();
    const auto map_fn = [fractal_iters](const Vec3& p) noexcept {
        return aphelio::scene::mandelbulb_de(p, fractal_iters).distance;
    };

    pool.parallel_for(0, h, [&](std::size_t py) {
        const float ndc_y = 1.0f - 2.0f * (static_cast<float>(py) + 0.5f) / static_cast<float>(h);

        for (std::size_t px = 0; px < w; ++px) {
            const float ndc_x = (2.0f * (static_cast<float>(px) + 0.5f) / static_cast<float>(w) - 1.0f) * aspect;
            const auto ray = camera.generate_ray(ndc_x, ndc_y);

            float dist_traveled = 0.0f;
            float trap = 1.0f;
            bool hit = false;
            int steps_taken = 0;
            Vec3 p{};

            for (int step = 0; step < max_steps; ++step) {
                steps_taken = step;
                p = ray.origin + ray.direction * dist_traveled;
                const auto sample = aphelio::scene::mandelbulb_de(p, fractal_iters);
                if (sample.distance < kHitEpsilon) {
                    hit = true;
                    trap = sample.trap;
                    break;
                }
                dist_traveled += sample.distance;
                if (dist_traveled > kMaxDist) {
                    break;
                }
            }

            Vec3 color;
            if (hit) {
                const Vec3 normal = aphelio::scene::estimate_normal(p, map_fn);
                const Vec3 view_dir = -ray.direction;

                const Vec3 base = fractal_palette(trap * 1.4f + 0.1f);
                const float diff = std::max(0.0f, aphelio::math::dot(normal, light_dir));
                const Vec3 half_vec = (light_dir + view_dir).normalized();
                const float spec = std::pow(std::max(0.0f, aphelio::math::dot(normal, half_vec)), 24.0f);
                const float rim = std::pow(1.0f - std::max(0.0f, aphelio::math::dot(normal, view_dir)), 2.5f);

                const float ao = 1.0f - static_cast<float>(steps_taken) / static_cast<float>(max_steps);
                const float ao_shaded = 0.2f + 0.8f * ao;

                color = base * (0.16f + 0.84f * diff) * ao_shaded
                    + Vec3{1.0f, 0.95f, 0.9f} * (spec * 0.55f * ao)
                    + Vec3{0.35f, 0.65f, 1.0f} * (rim * 0.4f);
            } else {
                const float glow = std::pow(static_cast<float>(steps_taken) / static_cast<float>(max_steps), 2.0f);
                color = shade_background(ray.direction) + Vec3{0.18f, 0.12f, 0.35f} * (glow * 0.5f);
            }

            fb.set_pixel(px, py, to_rgb8(color));
        }
    });
}

void render_basic_scene(
    aphelio::render::Framebuffer& fb,
    const aphelio::render::Camera& camera,
    float t,
    float quality,
    aphelio::core::ThreadPool& pool
) {
    const int max_steps = std::max(24, static_cast<int>(64.0f * quality));
    constexpr float kHitEpsilon = 0.004f;
    constexpr float kMaxDist = 20.0f;

    const std::size_t w = fb.width();
    const std::size_t h = fb.height();
    if (w == 0 || h == 0) {
        return;
    }

    const float aspect = static_cast<float>(w) / static_cast<float>(h);
    const Vec3 light_dir = Vec3{0.65f, 0.85f, 0.55f}.normalized();
    const auto map_fn = [t](const Vec3& p) noexcept {
        return aphelio::scene::map_basic_scene(p, t);
    };

    pool.parallel_for(0, h, [&](std::size_t py) {
        const float ndc_y = 1.0f - 2.0f * (static_cast<float>(py) + 0.5f) / static_cast<float>(h);

        for (std::size_t px = 0; px < w; ++px) {
            const float ndc_x = (2.0f * (static_cast<float>(px) + 0.5f) / static_cast<float>(w) - 1.0f) * aspect;
            const auto ray = camera.generate_ray(ndc_x, ndc_y);

            float dist_traveled = 0.0f;
            bool hit = false;
            Vec3 p{};

            for (int step = 0; step < max_steps; ++step) {
                p = ray.origin + ray.direction * dist_traveled;
                const float d = map_fn(p);
                if (d < kHitEpsilon) {
                    hit = true;
                    break;
                }
                dist_traveled += d;
                if (dist_traveled > kMaxDist) {
                    break;
                }
            }

            Vec3 color;
            if (hit) {
                const Vec3 normal = aphelio::scene::estimate_normal(p, map_fn);
                const Vec3 view_dir = -ray.direction;

                const Vec3 base_color{
                    0.35f + 0.35f * normal.x,
                    0.45f + 0.35f * normal.y,
                    0.75f + 0.25f * normal.z,
                };
                const float diff = std::max(0.0f, aphelio::math::dot(normal, light_dir));
                const Vec3 half_vec = (light_dir + view_dir).normalized();
                const float spec = std::pow(std::max(0.0f, aphelio::math::dot(normal, half_vec)), 32.0f);
                const float rim = std::pow(1.0f - std::max(0.0f, aphelio::math::dot(normal, view_dir)), 2.5f);

                color = base_color * (0.14f + 0.86f * diff)
                    + Vec3{1.0f, 0.96f, 0.9f} * (spec * 0.75f)
                    + Vec3{0.25f, 0.65f, 1.0f} * (rim * 0.45f);
            } else {
                color = shade_background(ray.direction);
            }

            fb.set_pixel(px, py, to_rgb8(color));
        }
    });
}

const char* scene_label(SceneKind scene) noexcept {
    switch (scene) {
        case SceneKind::BlackHole:  return "blackhole";
        case SceneKind::Mandelbulb: return "mandelbulb";
        case SceneKind::Basic:      return "basic";
    }
    return "blackhole";
}

}  // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    bool should_exit = false;
    const CliOptions opts = parse_cli(argc, argv, should_exit);
    if (should_exit) {
        return 0;
    }

    aphelio::core::ThreadPool pool(opts.threads == 0 ? std::thread::hardware_concurrency() : opts.threads);

    OrbitCamera orbit;
    orbit.reset(opts.scene);

    aphelio::render::TerminalRenderer terminal;
    aphelio::render::TerminalInput input;

    const bool fixed_size = opts.cols > 0 && opts.rows > 0;
    aphelio::render::TerminalSize size = fixed_size
        ? aphelio::render::TerminalSize{.cols = opts.cols, .rows = opts.rows}
        : aphelio::render::TerminalRenderer::query_size();
    std::size_t render_rows = size.rows > 1 ? size.rows - 1 : 1;

    aphelio::render::Framebuffer fb(size.cols * 2, render_rows * 4);
    if (!opts.bench) {
        terminal.enter();
        input.enable();
    }

    using clock = std::chrono::steady_clock;
    constexpr auto kTargetFrame = std::chrono::microseconds(16667);  // ~60 FPS

    const auto start_time = clock::now();
    auto last_frame_time = start_time;
    auto last_fps_time = start_time;
    std::size_t fps_frames = 0;
    std::size_t total_frames = 0;
    double current_fps = 0.0;
    double bench_render_ms = 0.0;

    char hud[224];

    while (g_running) {
        const auto frame_start = clock::now();
        const float dt = std::chrono::duration<float>(frame_start - last_frame_time).count();
        last_frame_time = frame_start;

        if (!opts.bench) {
            apply_input(input, orbit, opts.scene);
            if (!g_running) {
                break;
            }
        }

        if (orbit.auto_orbit) {
            const float orbit_speed = (opts.scene == SceneKind::BlackHole) ? 0.16f : 0.45f;
            orbit.yaw += dt * orbit_speed;
        }

        if (!fixed_size) {
            const auto new_size = aphelio::render::TerminalRenderer::query_size();
            if (new_size.cols != size.cols || new_size.rows != size.rows) {
                size = new_size;
                render_rows = size.rows > 1 ? size.rows - 1 : 1;
                fb.resize(size.cols * 2, render_rows * 4);
            }
        }

        const float fov = (opts.scene == SceneKind::BlackHole) ? 52.0f : 46.0f;
        const aphelio::render::Camera camera(
            orbit.position(),
            Vec3{0.0f, 0.0f, 0.0f},
            Vec3{0.0f, 1.0f, 0.0f},
            fov
        );

        const float elapsed = std::chrono::duration<float>(frame_start - start_time).count();
        switch (opts.scene) {
            case SceneKind::BlackHole:
                render_blackhole(fb, camera, elapsed, opts.quality, pool);
                break;
            case SceneKind::Mandelbulb:
                render_mandelbulb(fb, camera, opts.quality, pool);
                break;
            case SceneKind::Basic:
                render_basic_scene(fb, camera, elapsed, opts.quality, pool);
                break;
        }
        fb.swap();

        const auto render_done = clock::now();
        bench_render_ms += std::chrono::duration<double, std::milli>(render_done - frame_start).count();

        ++fps_frames;
        ++total_frames;
        const double fps_window = std::chrono::duration<double>(render_done - last_fps_time).count();
        if (fps_window >= 0.25) {
            current_fps = static_cast<double>(fps_frames) / fps_window;
            fps_frames = 0;
            last_fps_time = render_done;
        }

        if (!opts.bench) {
            std::snprintf(
                hud,
                sizeof(hud),
                "aphelio [%s] | %zux%zu px | %zuT | %.1f FPS | WASD orbit | Q/E zoom | Space pause | R reset | Esc quit",
                scene_label(opts.scene),
                fb.width(),
                fb.height(),
                pool.thread_count(),
                current_fps
            );
            terminal.present(fb, hud);
        }

        if (opts.max_frames > 0 && total_frames >= opts.max_frames) {
            break;
        }

        if (!opts.bench) {
            const auto frame_end = clock::now();
            const auto work_time = frame_end - frame_start;
            if (work_time < kTargetFrame) {
                std::this_thread::sleep_for(kTargetFrame - work_time);
            }
        }
    }

    if (opts.bench && total_frames > 0) {
        const double avg_ms = bench_render_ms / static_cast<double>(total_frames);
        const double avg_fps = avg_ms > 0.0 ? 1000.0 / avg_ms : 0.0;
        std::fprintf(
            stderr,
            "bench scene=%s size=%zux%zu px threads=%zu quality=%.2f frames=%zu avg_render=%.2f ms (%.1f FPS)\n",
            scene_label(opts.scene),
            fb.width(),
            fb.height(),
            pool.thread_count(),
            opts.quality,
            total_frames,
            avg_ms,
            avg_fps
        );
    }

    input.disable();
    terminal.leave();
    return 0;
}
