/*
 * Theme background underlay (theming.md "Components", background).
 *
 * A picture or a gradient behind the whole UI, drawn with raw OpenGL in
 * Slint's BeforeRendering notifier: right after the window clear, before
 * FemtoVG draws anything. Why not a Slint Image/Rectangle: FemtoVG shades
 * every pixel of a fill with its general shader and blends it, and on the
 * single-core Mali-G31 a full-window fill cost ~5-6 ms of GPU per animated
 * frame at 720x720 (CubeXX, 2026-12-22: one Home move 149 -> 265 ms of
 * GPU), enough to drop Home below 60 fps on HDMI. Here it is one opaque
 * quad with a one-fetch (or one-mix) shader and no blending.
 *
 * FemtoVG sets its whole GL state at the start of each render (program,
 * VAO, buffer, blend, cull, textures), so only what it does not reset is
 * restored here (unpack alignment). Without OpenGL (software renderer,
 * ui-shot) `available()` stays false and the Slint elements draw it.
 */

use glow::HasContext;
use slint::{ComponentHandle, GraphicsAPI, RenderingState};
use std::cell::RefCell;
use std::rc::Rc;

/* What the theme wants behind the UI. */
#[derive(Clone, Default)]
pub enum Background {
    #[default]
    None,
    /* From/to colours (linear RGB 0..1) and the CSS angle in degrees. */
    Gradient([f32; 3], [f32; 3], f32),
    /* A decoded RGB picture (already the class size) and its id. */
    Picture(Rc<(u32, u32, Vec<u8>)>, String),
}

struct Gl {
    gl: glow::Context,
    tex_prog: glow::Program,
    grad_prog: glow::Program,
    vbo: glow::Buffer,
    vao: Option<glow::VertexArray>,
    tex: Option<glow::Texture>,
    tex_id: String,
}

thread_local! {
    static WANT: RefCell<Background> = RefCell::new(Background::None);
    static AVAILABLE: RefCell<bool> = const { RefCell::new(false) };
}

/* True once the window has an OpenGL context to draw into. */
pub fn available() -> bool {
    AVAILABLE.with(|a| *a.borrow())
}

pub fn set(ui: &crate::HomeWindow, bg: Background) {
    WANT.with(|w| *w.borrow_mut() = bg);
    ui.window().request_redraw();
}

const VERT: &str = "attribute vec2 pos;
varying vec2 uv;
void main() {
    uv = vec2(pos.x * 0.5 + 0.5, 0.5 - pos.y * 0.5);
    gl_Position = vec4(pos, 0.0, 1.0);
}";

const TEX_FRAG: &str = "precision mediump float;
varying vec2 uv;
uniform sampler2D tex;
void main() { gl_FragColor = vec4(texture2D(tex, uv).rgb, 1.0); }";

/* CSS linear-gradient: dir = (sin a, -cos a) with y down, the gradient line
 * as long as the box projected on it (`span`). t is affine in the position
 * and in 0..1 at the corners, so it is computed per vertex: the fragment
 * shader only writes the interpolated colour (the Mali-G31's ALU is the
 * scarce part). */
const GRAD_VERT: &str = "attribute vec2 pos;
uniform vec3 from;
uniform vec3 to;
uniform vec2 dir;
uniform vec2 size;
uniform float span;
varying vec3 col;
void main() {
    vec2 uv = vec2(pos.x * 0.5, -pos.y * 0.5);
    col = mix(from, to, dot(uv * size, dir) / span + 0.5);
    gl_Position = vec4(pos, 0.0, 1.0);
}";

const GRAD_FRAG: &str = "precision mediump float;
varying vec3 col;
void main() { gl_FragColor = vec4(col, 1.0); }";

unsafe fn program(gl: &glow::Context, vert: &str, frag: &str) -> Option<glow::Program> {
    let p = gl.create_program().ok()?;
    for (kind, src) in [(glow::VERTEX_SHADER, vert), (glow::FRAGMENT_SHADER, frag)] {
        let s = gl.create_shader(kind).ok()?;
        gl.shader_source(s, src);
        gl.compile_shader(s);
        if !gl.get_shader_compile_status(s) {
            eprintln!("underlay: shader: {}", gl.get_shader_info_log(s));
            return None;
        }
        gl.attach_shader(p, s);
        gl.delete_shader(s);
    }
    gl.bind_attrib_location(p, 0, "pos");
    gl.link_program(p);
    if !gl.get_program_link_status(p) {
        eprintln!("underlay: link: {}", gl.get_program_info_log(p));
        return None;
    }
    Some(p)
}

impl Gl {
    unsafe fn new(gl: glow::Context) -> Option<Self> {
        let tex_prog = program(&gl, VERT, TEX_FRAG)?;
        let grad_prog = program(&gl, GRAD_VERT, GRAD_FRAG)?;
        let vbo = gl.create_buffer().ok()?;
        let vao = gl.create_vertex_array().ok();
        if let Some(vao) = vao {
            gl.bind_vertex_array(Some(vao));
        }
        gl.bind_buffer(glow::ARRAY_BUFFER, Some(vbo));
        let quad: [f32; 8] = [-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0];
        let bytes: Vec<u8> = quad.iter().flat_map(|f| f.to_ne_bytes()).collect();
        gl.buffer_data_u8_slice(glow::ARRAY_BUFFER, &bytes, glow::STATIC_DRAW);
        gl.enable_vertex_attrib_array(0);
        gl.vertex_attrib_pointer_f32(0, 2, glow::FLOAT, false, 8, 0);
        gl.bind_vertex_array(None);
        Some(Gl { gl, tex_prog, grad_prog, vbo, vao, tex: None, tex_id: String::new() })
    }

    unsafe fn upload(&mut self, pic: &(u32, u32, Vec<u8>), id: &str) {
        let gl = &self.gl;
        if let Some(t) = self.tex.take() {
            gl.delete_texture(t);
        }
        let Ok(t) = gl.create_texture() else { return };
        gl.active_texture(glow::TEXTURE0);
        gl.bind_texture(glow::TEXTURE_2D, Some(t));
        gl.pixel_store_i32(glow::UNPACK_ALIGNMENT, 1);
        gl.tex_image_2d(glow::TEXTURE_2D, 0, glow::RGB as i32, pic.0 as i32, pic.1 as i32, 0, glow::RGB, glow::UNSIGNED_BYTE,
            glow::PixelUnpackData::Slice(Some(&pic.2)));
        gl.pixel_store_i32(glow::UNPACK_ALIGNMENT, 4);
        for (k, v) in [(glow::TEXTURE_MIN_FILTER, glow::LINEAR), (glow::TEXTURE_MAG_FILTER, glow::LINEAR),
                       (glow::TEXTURE_WRAP_S, glow::CLAMP_TO_EDGE), (glow::TEXTURE_WRAP_T, glow::CLAMP_TO_EDGE)] {
            gl.tex_parameter_i32(glow::TEXTURE_2D, k, v as i32);
        }
        gl.bind_texture(glow::TEXTURE_2D, None);
        self.tex = Some(t);
        self.tex_id = id.to_owned();
    }

    unsafe fn draw(&mut self, bg: &Background, w: u32, h: u32) {
        if let Background::Picture(pic, id) = bg {
            if self.tex_id != *id {
                self.upload(pic, id);
            }
        }
        let gl = &self.gl;
        gl.viewport(0, 0, w as i32, h as i32);
        gl.disable(glow::BLEND);
        gl.disable(glow::CULL_FACE);
        gl.disable(glow::STENCIL_TEST);
        gl.disable(glow::SCISSOR_TEST);
        match bg {
            Background::None => return,
            Background::Picture(..) => {
                let Some(t) = self.tex else { return };
                gl.use_program(Some(self.tex_prog));
                gl.active_texture(glow::TEXTURE0);
                gl.bind_texture(glow::TEXTURE_2D, Some(t));
                gl.uniform_1_i32(gl.get_uniform_location(self.tex_prog, "tex").as_ref(), 0);
            }
            Background::Gradient(from, to, angle) => {
                let p = self.grad_prog;
                gl.use_program(Some(p));
                let a = angle.to_radians();
                let (dx, dy) = (a.sin(), -a.cos());
                let (fw, fh) = (w as f32, h as f32);
                /* uv grows downwards: dy as is (y down). */
                gl.uniform_3_f32(gl.get_uniform_location(p, "from").as_ref(), from[0], from[1], from[2]);
                gl.uniform_3_f32(gl.get_uniform_location(p, "to").as_ref(), to[0], to[1], to[2]);
                gl.uniform_2_f32(gl.get_uniform_location(p, "dir").as_ref(), dx, dy);
                gl.uniform_2_f32(gl.get_uniform_location(p, "size").as_ref(), fw, fh);
                gl.uniform_1_f32(gl.get_uniform_location(p, "span").as_ref(), (fw * dx).abs() + (fh * dy).abs());
            }
        }
        match self.vao {
            Some(vao) => gl.bind_vertex_array(Some(vao)),
            None => {
                gl.bind_buffer(glow::ARRAY_BUFFER, Some(self.vbo));
                gl.enable_vertex_attrib_array(0);
                gl.vertex_attrib_pointer_f32(0, 2, glow::FLOAT, false, 8, 0);
            }
        }
        gl.draw_arrays(glow::TRIANGLE_STRIP, 0, 4);
        gl.bind_vertex_array(None);
        gl.bind_texture(glow::TEXTURE_2D, None);
        gl.use_program(None);
        gl.enable(glow::BLEND);
    }
}

/* Hooks the underlay into the window's renderer (once, at start). Slint
 * takes one rendering notifier per window: `after` runs after every
 * rendered frame (the boot animation's frame pacing, main.rs). False
 * without a notifier (software renderer). */
pub fn install(ui: &crate::HomeWindow, mut after: impl FnMut() + 'static) -> bool {
    let weak = ui.as_weak();
    let mut state: Option<Gl> = None;
    let r = ui.window().set_rendering_notifier(move |rs, api| match rs {
        RenderingState::AfterRendering => after(),
        RenderingState::RenderingSetup => {
            if let GraphicsAPI::NativeOpenGL { get_proc_address } = api {
                let gl = unsafe { glow::Context::from_loader_function_cstr(|s| get_proc_address(s)) };
                state = unsafe { Gl::new(gl) };
                AVAILABLE.with(|a| *a.borrow_mut() = state.is_some());
                /* Not from inside the renderer's setup. */
                let weak = weak.clone();
                slint::Timer::single_shot(std::time::Duration::ZERO, move || {
                    if let Some(ui) = weak.upgrade() {
                        crate::themes::underlay_ready(&ui);
                    }
                });
            }
        }
        RenderingState::BeforeRendering => {
            let (Some(gl), Some(ui)) = (state.as_mut(), weak.upgrade()) else { return };
            if !ui.get_underlay_wanted() {
                return;
            }
            let size = ui.window().size();
            WANT.with(|w| unsafe { gl.draw(&w.borrow(), size.width, size.height) });
        }
        RenderingState::RenderingTeardown => {
            if let Some(g) = state.take() {
                unsafe {
                    g.gl.delete_program(g.tex_prog);
                    g.gl.delete_program(g.grad_prog);
                    g.gl.delete_buffer(g.vbo);
                    if let Some(v) = g.vao {
                        g.gl.delete_vertex_array(v);
                    }
                    if let Some(t) = g.tex {
                        g.gl.delete_texture(t);
                    }
                }
            }
            AVAILABLE.with(|a| *a.borrow_mut() = false);
        }
        _ => {}
    });
    r.is_ok()
}
