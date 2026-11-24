#include "src/br_mesh.h"
#include "src/br_shaders.h"
#include "src/br_plot.h"
#include "src/br_math.h"
#include "src/br_theme.h"
#include "src/br_anim.h"
#include "src/br_gl.h"

static BR_THREAD_LOCAL struct {
  br_shaders_t* shaders;
  bool* debug;
  br_theme_t* theme;
  br_anims_t* anims;
} br_mesh_state;

void br_mesh_construct(br_shaders_t* shaders, bool* debug, br_theme_t* theme, br_anims_t* anims) {
  br_mesh_state.shaders = shaders;
  br_mesh_state.debug = debug;
  br_mesh_state.theme = theme;
  br_mesh_state.anims = anims;
}

void br_mesh_gen_bb(br_mesh_line_t args, br_bb_t bb) {
  float xmi = bb.min_x, ymi = bb.min_y , xma = bb.max_x, yma = bb.max_y;
  br_vec2_t v[5] = {
    BR_VEC2(xmi, ymi),
    BR_VEC2(xma, ymi),
    BR_VEC2(xma, yma),
    BR_VEC2(xmi, yma),
    BR_VEC2(xmi, ymi),
  };

  br_mesh_gen_line_strip(args, v, 5);
}

void br_mesh_gen_point(br_mesh_line_t args, br_vec2_t point) {
  br_vec2d_t size = BR_VEC2D(args.zoom.x * .01f, args.zoom.y * .01f);
  br_mesh_gen_bb(args, (br_bb_t) {
      .min_x = (float)(point.x - size.x / 2),
      .min_y = (float)(point.y - size.y / 2),
      .max_x = (float)(point.x + size.x / 2),
      .max_y = (float)(point.y + size.y / 2),
  });
}

void br_mesh_gen_point1(br_mesh_line_t args, br_vec2_t point, br_vec2_t size) {
  br_mesh_gen_bb(args, (br_bb_t) {
      .min_x = point.x - size.x / 2,
      .min_y = point.y - size.y / 2,
      .max_x = point.x + size.x / 2,
      .max_y = point.y + size.y / 2,
  });
}

void br_mesh_gen_line(br_mesh_line_t* args, br_vec2_t startPos, br_vec2_t endPos) {
  br_vec2_t const delta = br_vec2_sub(endPos, startPos);

  br_vec2d_t strip[2] = {
    BR_VEC2D(startPos.x, startPos.y),
    BR_VEC2D(endPos.x, endPos.y),
  };

  float thick = args->line_thickness;
  br_vec2d_t zoom = args->zoom;
  br_vec2d_t screen = args->screen_size;
  br_vec2d_t offset = args->offset;

  br_vec2d_t normal = br_vec2d_normalize(br_vec2d_mul(BR_VEC2D(delta.y, -delta.x), zoom));
  br_vec2d_t dif = br_vec2d_scale(normal, thick);
  double eps = DBL_EPSILON*10e8;
  br_vec2d_t dif0 = br_vec2d_max(br_vec2d_scale(zoom, 0.1), br_vec2d_scale(strip[0], eps));
  br_vec2d_t dif1 = br_vec2d_max(br_vec2d_scale(zoom, 0.1), br_vec2d_scale(strip[1], eps));
  br_vec2d_t poss[4] = {
    br_vec2d_add(strip[0], br_vec2d_mul(dif, dif0)),
    br_vec2d_add(strip[0], br_vec2d_mul(br_vec2d_scale(dif, -1.0), dif0)),
    br_vec2d_add(strip[1], br_vec2d_mul(br_vec2d_scale(dif, -1.0), dif1)),
    br_vec2d_add(strip[1], br_vec2d_mul(dif, dif1)),
  };
  br_vec2d_t fact = br_vec2d_div(screen, BR_VEC2D(screen.y, screen.y));
  fact = br_vec2d_mul(fact, zoom);
  for (int i = 0; i < 4; ++i) {
    poss[i] = br_vec2d_sub(poss[i], offset);
    poss[i] = br_vec2d_div(poss[i], fact);
    poss[i] = br_vec2d_scale(poss[i], 2.f);
  }

  br_vec2_t cur[2] = {BR_VEC2((float)poss[0].x, (float)poss[0].y), BR_VEC2((float)poss[1].x, (float)poss[1].y) };
  br_vec2_t mid = br_vec2_add(br_vec2_scale(cur[0], 0.5f), br_vec2_scale(cur[1], 0.5f));

  br_shader_line_push_quad(br_mesh_state.shaders->line, (br_shader_line_el_t[4]) {
      { .pos_delta = BR_VEC4((float)poss[0].x, (float)poss[0].y, 0.98f,  1.f) },
      { .pos_delta = BR_VEC4((float)poss[1].x, (float)poss[1].y, 0.98f, -1.f) },
      { .pos_delta = BR_VEC4((float)poss[2].x, (float)poss[2].y, 0.98f, -1.f) },
      { .pos_delta = BR_VEC4((float)poss[3].x, (float)poss[3].y, 0.98f,  1.f) },
  });

  if (args->prev[0].x != 0.f || args->prev[1].x != 0.f || args->prev[0].y != 0.f || args->prev[1].y != 0.f) {
    if (false == br_vec2_ccv(mid, args->prev[1], cur[0])) {
      br_shader_line_push_tri(br_mesh_state.shaders->line, (br_shader_line_el_t[3]) {
          { .pos_delta = BR_VEC4(mid.x, mid.y, 0.98f,  0.f) },
          { .pos_delta = BR_VEC4(args->prev[1].x, args->prev[1].y, 0.98f, 1.f) },
          { .pos_delta = BR_VEC4(cur[0].x, cur[0].y, 0.98f, 1.f) },
      });
    }
    if (true == br_vec2_ccv(mid, args->prev[0], cur[1])) {
      br_shader_line_push_tri(br_mesh_state.shaders->line, (br_shader_line_el_t[3]) {
          { .pos_delta = BR_VEC4(mid.x, mid.y, 0.98f,  0.f) },
          { .pos_delta = BR_VEC4(cur[1].x, cur[1].y, 0.98f, 1.f) },
          { .pos_delta = BR_VEC4(args->prev[0].x, args->prev[0].y, 0.98f, 1.f) },
      });
    }
  }

  args->prev[0] = BR_VEC2((float)poss[2].x, (float)poss[2].y);
  args->prev[1] = BR_VEC2((float)poss[3].x, (float)poss[3].y);

  if (*br_mesh_state.debug) {
    *br_mesh_state.debug = false;
    br_mesh_gen_point(*args, startPos);
    br_mesh_gen_point(*args, endPos);
    *br_mesh_state.debug = true;
  }
}

void br_mesh_gen_line_strip(br_mesh_line_t args, br_vec2_t const * points, size_t len) {
  for (size_t v = 0; v < (len - 1); ++v) br_mesh_gen_line(&args, points[v], points[v + 1]);
}

void br_mesh_gen_line_strip2(br_mesh_line_t args, float const* xs, float const* ys, size_t len) {
  for (size_t v = 0; v < (len - 1); ++v)
    br_mesh_gen_line(&args, BR_VEC2(xs[v], ys[v]), BR_VEC2(xs[v+1], ys[v+1]));
}

void br_mesh_3d_gen_line2(const br_mesh_line_3d_t* args, br_vec3_t mp1, br_vec3_t mp2) {
  br_vec3_t ep = br_vec3_normalize(br_vec3_sub(args->eye, mp1));
  br_vec3_t te = br_vec3_normalize(br_vec3_sub(args->target, args->eye));
  br_vec3_t tangent = br_vec3_normalize(br_vec3_sub(mp2, mp1));
  br_vec3_t right = br_vec3_normalize(br_vec3_cross(tangent, ep));
  if (right.x == 0 && right.y == 0 && right.z == 0) {
    return;
  }
  float thick1 = br_vec3_dist(args->eye, mp1) * 0.005f * args->line_thickness;
  float thick2 = br_vec3_dist(args->eye, mp2) * 0.005f * args->line_thickness;
  br_vec3_t right_scale1 = br_vec3_scale(right, thick1);
  br_vec3_t right_scale2 = br_vec3_scale(right, thick2);
  br_shader_line_3d_push_quad(br_mesh_state.shaders->line_3d, (br_shader_line_3d_el_t[4]) {
      { .pos = mp1,                            .normal = te    },
      { .pos = br_vec3_add(mp1, right_scale1), .normal = right },
      { .pos = br_vec3_add(mp2, right_scale2), .normal = right },
      { .pos = mp2,                            .normal = te    },
  });

  br_vec3_t left = br_vec3_scale(right, -1.f);
  br_vec3_t left_scale1 = br_vec3_scale(left, thick1);
  br_vec3_t left_scale2 = br_vec3_scale(left, thick2);
  br_shader_line_3d_push_quad(br_mesh_state.shaders->line_3d, (br_shader_line_3d_el_t[4]) {
      { .pos = br_vec3_add(mp1, left_scale1), .normal = left },
      { .pos = mp1,                           .normal = te   },
      { .pos = mp2,                           .normal = te   },
      { .pos = br_vec3_add(mp2, left_scale2), .normal = left },
  });
}

void br_mesh_3d_gen_line(const br_mesh_line_3d_t* args, br_vec3_t p1, br_vec3_t p2) {
  br_vec3_t mp1 = br_vec3_transform_scale(p1, args->model);
  br_vec3_t mp2 = br_vec3_transform_scale(p2, args->model);
  br_vec3_t diff = br_vec3_sub(mp2, mp1);
  float diff_sq = br_vec3_dot(diff, diff);
  if (diff_sq < 1e-6f) return;  // Degenerate line
  br_vec3_t ep = br_vec3_sub(args->eye, mp1);
  float t = br_vec3_dot(ep, diff) / diff_sq;
  t = fmaxf(0.0f, fminf(1.0f, t));
  if (t <= 0.f || t >= 1) {
    br_mesh_3d_gen_line2(args, mp1, mp2);
  } else {
    br_vec3_t closest = br_vec3_add(mp1, br_vec3_scale(diff, t));
    br_mesh_3d_gen_line2(args, mp1, closest);
    br_mesh_3d_gen_line2(args, closest, mp2);
  }
}

void br_mesh_3d_gen_line_strip(br_mesh_line_3d_t args, br_vec3_t const* ps, size_t len) {
  for (size_t i = 0; i < len - 1; ++i) br_mesh_3d_gen_line(&args, ps[i], ps[i + 1]);
}

void br_mesh_3d_gen_line_strip1(br_mesh_line_3d_t args, float const* xs, float const* ys, float const* zs, size_t len) {
  for (size_t i = 0; i < len - 1; ++i) br_mesh_3d_gen_line(&args, BR_VEC3(xs[i], ys[i], zs[i]), BR_VEC3(xs[i + 1], ys[i + 1], zs[i + 1]));
}

void br_mesh_3d_gen_line_strip2(br_mesh_line_3d_t args, br_vec2_t const* ps, size_t len) {
  for (size_t i = 0; i < len - 1; ++i) br_mesh_3d_gen_line(&args,
      BR_VEC3(ps[i].x, ps[i].y, 0),
      BR_VEC3(ps[i+1].x, ps[i+1].y, 0));
}

void br_mesh_3d_gen_line_strip3(br_mesh_line_3d_t args, float const* xs, float const* ys, size_t len) {
  for (size_t i = 0; i < len - 1; ++i) br_mesh_3d_gen_line(&args,
      BR_VEC3(xs[i], ys[i], 0),
      BR_VEC3(xs[i+1], ys[i+1], 0));
}

br_extent_t brui_resizable_cur_extent(int resizable_handle);

br_vec3_t get_zero_z(br_vec3_t p1, br_vec4_t p2) {
  p2 = br_vec4_scale(p2, 1.f/p2.w);
  br_vec3_t k = br_vec3_sub(p1, p2.xyz);
  br_vec3_t d = br_vec3_sub(p1, k);
  float t0 = -d.z/k.z;
  br_vec3_t zeroz = br_vec3_add(br_vec3_scale(k, t0), d);
  return zeroz;
}
