#include "src/br_pp.h"
#include "src/br_resampling.h"
#include "src/br_da.h"
#include "src/br_data.h"
#include "src/br_math.h"
#include "src/br_memory.h"
#include "src/br_mesh.h"
#include "include/brplat.h"
#include "src/br_plot.h"
#include "src/br_shaders.h"
#include "src/br_anim.h"
#include "src/br_series.h"
#include "src/br_camera.h"

// Memory[MB] - MAX_LEN
// 53         - 128
// 54.5       - 64
// 57.8       - 32
// 64.1       - 16
// 64.78      - 8
// 78.1       - 4
// 104.8      - 2
#define RESAMPLING_NODE_MAX_LEN 16

#if defined(_MSC_VER)
#  define BR_ISNANF(value) isnanf(value)
#else
// Windows don't have floats...
#  define BR_ISNANF(value) isnan(value)
#endif

static void br_line_culler_push_point(br_line_culler_t* lc, br_vec2_t p, br_vec2_t plot_size);
static void br_line_culler_push_line_strip(br_vec2_t const* points, size_t n, br_line_culler_t* lc, br_vec2_t plot_size);
static void br_line_culler_end(br_line_culler_t* lc);
static void br_line_culler_push_line_strip2(float const* xs, float const* ys, size_t n, br_line_culler_t* lc, br_vec2_t plot_size);

static inline float min4(float a, float b, float c, float d);
static inline float min6(float a, float b, float c, float d, float e, float f);
static inline float max3(float a, float b, float c);
static inline float max4(float a, float b, float c, float d);
static inline float max6(float a, float b, float c, float d, float e, float f);

static inline bool br_resampling_nodes_2d_is_inside(br_resampling_nodes_t res, float const* xs, float const* ys, br_extent_t rect);
static bool br_resampling_nodes_2d_is_inside_3d(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, br_mat_t mat);
static br_vec2_t br_resampling_nodes_2d_get_ratios(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, float screen_width, float screen_height);
static br_vec2_t br_resampling_nodes_2d_get_ratios_3d(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, br_mat_t mvp);

static bool br_resampling_nodes_3d_is_inside(br_resampling_nodes_3d_t const* res, br_data_t const* data, br_mat_t mvp);
static void br_resampling_debug_3d(br_resampling_t const* r, br_resampling_nodes_3d_t const* res, br_data_t const* data);
static br_vec2_t br_resampling_nodes_3d_get_ratios(br_resampling_nodes_3d_t const* res, br_data_t const* data, br_vec3_t look_dir);
static void br_resampling_nodes_deinit(br_resampling_t* nodes);
static bool br_resampling_nodes_2d_push_point(br_resampling_nodes_2d_allocator_t* nodes, size_t node_index, uint32_t index, float const* xs, float const* ys);
static bool br_resampling_nodes_3d_push_point(br_resampling_nodes_3d_allocator_t* nodes, size_t node_index, uint32_t index, float const* xs, float const* ys, float const* zs);


static BR_THREAD_LOCAL struct {
  uint32_t powers_base;
  uint32_t powers[32];
  br_shaders_t* shaders;
  float* min_sampling;
  float* cull_min;
  br_anims_t* anims;
  br_serieses_t* serieses;
  br_cameras_t* cameras;
} br_resampling;

void br_resampling_construct(br_shaders_t* shaders, float* min_sampling, float* cull_min, br_anims_t* anims, br_serieses_t* serieses, br_cameras_t* cameras) {
  br_resampling.anims = anims;
  br_resampling.serieses = serieses;
  br_resampling.powers_base = 2;

  br_resampling.powers[0] = 1;
  br_resampling.powers[1] = br_resampling.powers_base;
  for (int i = 2; i < 32; ++i) {
    br_resampling.powers[i] = br_resampling.powers[i - 1] * br_resampling.powers_base;
  }

  br_resampling.shaders = shaders;
  br_resampling.min_sampling = min_sampling;
  br_resampling.cull_min = cull_min;
  br_resampling.cameras = cameras;
}

br_resampling_t* br_resampling_malloc(br_data_kind_t kind) {
  br_resampling_t* r = (br_resampling_t*)BR_CALLOC(1, sizeof(*r));
  if (r == NULL) return NULL;
  r->kind = kind;
  r->something = 0.02f;
  r->something2 = 0.001f;
  return r;
}

void br_resampling_empty(br_resampling_t* res) {
  if (NULL == res) return;
  br_resampling_nodes_deinit(res);
}

void br_resampling_free(br_resampling_t* r) {
  if (NULL == r) return;
  br_resampling_nodes_deinit(r);
  BR_FREE(r);
}

void br_resampling_add_point(br_resampling_t* r, const br_data_t *pg, uint32_t index) {
  if (r->dd.len == 0) {
    switch (r->kind) {
      case br_data_kind_2d: { br_da_push_t(br_u32, (r->dd), (br_resampling_nodes_2d_t){0}); break; }
      case br_data_kind_3d: { br_da_push_t(br_u32, (r->ddd), (br_resampling_nodes_3d_t){0}); break; }
      default: BR_UNREACHABLE("kind %d", r->kind);
    }
  }
  float* xs = br_data_series_local(*pg, 0);
  float* ys = br_data_series_local(*pg, 1);
  switch (r->kind) {
    case br_data_kind_2d: { br_resampling_nodes_2d_push_point(&r->dd, 0, index, xs, ys); break; }
    case br_data_kind_3d: { br_resampling_nodes_3d_push_point(&r->ddd, 0, index, xs, ys, br_data_series_local(*pg, 2)); break; }
    default: BR_UNREACHABLE("kind %d", r->kind);
  }
}

#define BR_STACK_PUSH(VAL) stack[stack_len++] = VAL
#define BR_STACK_POP() stack_len > 0 ? stack[--stack_len] : 0xFFFFFFFF;
bool br_resampling_get_point_at2(br_data_t data, br_vec2d_t vecd, float* dist, br_u32* out_index) {
  // NOTE: (2**64)*64 = 2**69 = 10**19 elements
  //       data.len can not be larger than 2**64, so we are good..
  br_u32 stack[64] /* = undefined */;
  int stack_len = 0;
  br_u32 cur_node /* = undefined */; ;
  br_vec2_t vec = br_data_v2_to_local(data, vecd);
  br_extent_t ex = BR_EXTENT(vec.x - *dist/2, vec.y + *dist/2, *dist, *dist);
  br_resampling_nodes_2d_allocator_t rns = data.resampling->dd;
  float* xs = br_data_series_local(data, 0);
  float* ys = br_data_series_local(data, 1);
  if (rns.len == 0) return false;
  bool found = false;

  BR_STACK_PUSH(0);
  while (stack_len > 0) {
    cur_node = BR_STACK_POP();
    br_resampling_nodes_2d_t node = rns.arr[cur_node];
    if (br_resampling_nodes_2d_is_inside(node.base, xs, ys, ex)) {
      if (node.base.depth == 0) {
        for (br_u32 i = 0; i < node.base.len_with_nans; ++i) {
          br_u32 index = i + node.base.index_start;
          if (BR_ISNANF(xs[index])) continue;
          float cur_dist = br_vec2_dist(BR_VEC2(xs[index], ys[index]), vec);
          if (cur_dist < *dist) {
            *out_index = index;
            *dist = cur_dist;
            found = true;
          }
        }
      } else {
        BR_STACK_PUSH(node.base.child1);
        BR_STACK_PUSH(node.base.child2);
      }
    }
  }
  return found;
}

br_bb3_t br_resampling_bb3_local(br_resampling_t* res, br_data_t data, br_u32 node_index) {
  switch (data.kind) {
    case br_data_kind_3d: {
      br_resampling_nodes_3d_allocator_t rns = res->ddd;
      br_resampling_nodes_3d_t node = rns.arr[node_index];
      return (br_bb3_t){ .min = BR_VEC3(br_data_local(data, 0, node.base.min_index_x), br_data_local(data, 1, node.base.min_index_y), br_data_local(data, 2, node.min_index_z)),
                         .max = BR_VEC3(br_data_local(data, 0, node.base.max_index_x), br_data_local(data, 1, node.base.max_index_y), br_data_local(data, 2, node.max_index_z)) };
    } break;
    case br_data_kind_2d: {
      br_resampling_nodes_2d_allocator_t rns = res->dd;
      br_resampling_nodes_2d_t node = rns.arr[node_index];
      return (br_bb3_t){ .min = BR_VEC3(br_data_local(data, 0, node.base.min_index_x), br_data_local(data, 1, node.base.min_index_y), 0.f),
                         .max = BR_VEC3(br_data_local(data, 0, node.base.max_index_x), br_data_local(data, 1, node.base.max_index_y), 0.f) };
    } break;
    default: BR_UNREACHABLE("Data kind: %d", data.kind); break;
  }
  BR_RETURN_IF_TINY_C((br_bb3_t){0});
}

static void br_resampling_get_info(br_resampling_t* res, br_data_kind_t kind, br_u32 node_index, br_u32* child1, br_u32* child2, br_u32* depth, br_u32* index_start, br_u32* node_len) {
  br_resampling_nodes_t base;
  switch (kind) {
    case br_data_kind_2d: base = res->dd.arr[node_index].base; break;
    case br_data_kind_3d: base = res->ddd.arr[node_index].base; break;
    default: BR_UNREACHABLE("Data kind: %d", kind); break;
  }
  *child1 = base.child1;
  *child2 = base.child2;
  *depth = base.depth;
  *index_start = base.index_start;
  *node_len = base.len_with_nans;
}


bool br_resampling_get_point_at3(br_data_t data, br_vec3d_t fromd, br_vec3d_t tod, float* dist, br_u32* out_index) {
  if (data.resampling->common.len == 0) return false;

  // NOTE: (2**64)*64 = 2**69 = 10**19 elements
  //       data.len can not be larger than 2**64, so we are good..
  br_u32 stack[64] /* = undefined */;
  int stack_len = 0;
  br_u32 cur_node /* = undefined */; ;
  br_u32 child1, child2, depth, index_start, node_len;

  br_vec3_t from = br_data_v3_to_local(data, fromd);
  br_vec3_t to =   br_data_v3_to_local(data, tod);
  bool found = false;

  BR_STACK_PUSH(0);
  while (stack_len > 0) {
    cur_node = BR_STACK_POP();
    br_bb3_t bb = br_resampling_bb3_local(data.resampling, data, cur_node);
    br_resampling_get_info(data.resampling, data.kind, cur_node, &child1, &child2, &depth, &index_start, &node_len);
    if (br_col_line_bb(from, to, bb) || br_vec3_line_dist2(from, to, br_vec3_scale(br_vec3_add(bb.min, bb.max), 0.5f)) < *dist) {
      if (depth == 0) {
        for (br_u32 i = 0; i < node_len; ++i) {
          br_u32 index = i + index_start;
          float cur_dist = br_vec3_line_dist2(from, to, br_data_v3_local(data, index));
          if (cur_dist < *dist) {
            *out_index = index;
            *dist = cur_dist;
            found = true;
          }
        }
      } else {
        BR_STACK_PUSH(child1);
        BR_STACK_PUSH(child2);
      }
    }
  }
  return found;
}
#undef BR_STACK_PUSH
#undef BR_STACK_POP

br_vec3_t br_resampling_curv(const br_data_t* data) {
  switch (data->kind) {
    case br_data_kind_2d: {
      // NOTE: For all usescases it don't matter it's hardcoded.
      //       Only important thing is that it's on xy plane.
      return BR_VEC3(1, 0, 0);
    } break;
    case br_data_kind_3d: {
      if (NULL == data->resampling) return BR_VEC3(0, 0, 0);
      if (NULL == data->resampling->ddd.arr) return BR_VEC3(0, 0, 0);
      return data->resampling->ddd.arr[0].curvature;
    } break;
    default: BR_UNREACHABLE("Data kind: %d", data->kind);
  }
}

void br_resampling_reset(br_resampling_t* res) {
  res->common.len = 0;
}

static void br_resampling_nodes_deinit(br_resampling_t* nodes) {
  if (nodes == NULL) return;
  if (nodes->common.arr) BR_FREE(nodes->common.arr);
  nodes->common.len = 0;
  nodes->common.cap = 0;
  nodes->common.arr = NULL;
}

static bool br_resampling_nodes_2d_push_point(br_resampling_nodes_2d_allocator_t* nodes, size_t node_index, uint32_t index, float const* xs, float const* ys) {
  br_resampling_nodes_2d_t node = nodes->arr[node_index];
  ++node.base.len_with_nans;
  if (BR_ISNANF((xs[index]))) {
    node.base.last_nan_index = index;
    if (node.base.depth > 0) {
      if (false == br_resampling_nodes_2d_push_point(nodes, node.base.child2, index, xs, ys)) {
        return false;
      }
    }
  } else {
    ++node.base.len_without_nans;
    if (node.base.len_without_nans == 1) {
      node.base.index_start =
      node.base.max_index_y =
      node.base.min_index_y =
      node.base.max_index_x =
      node.base.min_index_x = index;
    } else {
      if (ys[index] < ys[node.base.min_index_y]) node.base.min_index_y = index;
      if (ys[index] > ys[node.base.max_index_y]) node.base.max_index_y = index;
      if (xs[index] < xs[node.base.min_index_x]) node.base.min_index_x = index;
      if (xs[index] > xs[node.base.max_index_x]) node.base.max_index_x = index;
      if (node.base.depth > 0) {
        if (false == br_resampling_nodes_2d_push_point(nodes, node.base.child2, index, xs, ys)) {
          return false;
        }
      }
      uint32_t power = br_resampling.powers[node.base.depth];
      bool split = (node_index == 0 && node.base.len_without_nans == RESAMPLING_NODE_MAX_LEN * power) ||
        (node_index != 0 && node.base.len_without_nans > RESAMPLING_NODE_MAX_LEN * power);
      if (split) {
        br_resampling_nodes_2d_t left = node;
        br_resampling_nodes_2d_t right = {0};
        br_da_push_t(br_u32, *nodes, left);
        node.base.child1 = nodes->len - 1;
        br_da_push_t(br_u32, *nodes, right);
        node.base.child2 = nodes->len - 1;
        ++node.base.depth;
      }
    }
  }
  nodes->arr[node_index] = node;
  return true;
}

static bool br_resampling_nodes_3d_push_point(br_resampling_nodes_3d_allocator_t* nodes, size_t node_index, uint32_t index,
    float const* xs, float const* ys, float const* zs) {
  br_resampling_nodes_3d_t node = nodes->arr[node_index];
  ++node.base.len_with_nans;

  if (BR_ISNANF(xs[index])) {
    node.base.last_nan_index = index;
    if (node.base.depth > 0) {
      if (false == br_resampling_nodes_3d_push_point(nodes, node.base.child2, index, xs, ys, zs)) {
        return false;
      }
    }
  } else {
    ++node.base.len_without_nans;
    if (node.base.len_without_nans == 1) {
      node.base.index_start =
      node.max_index_z =
      node.min_index_z =
      node.base.max_index_y =
      node.base.min_index_y =
      node.base.max_index_x =
      node.base.min_index_x = index;
      node.curvature = BR_VEC3(0, 0, 0);
    } else {
      br_vec3_t v = BR_VEC3(xs[index], ys[index], zs[index]);
      if (zs[index] < zs[node.min_index_z]) node.min_index_z = index;
      if (zs[index] > zs[node.max_index_z]) node.max_index_z = index;
      if (ys[index] < ys[node.base.min_index_y]) node.base.min_index_y = index;
      if (ys[index] > ys[node.base.max_index_y]) node.base.max_index_y = index;
      if (xs[index] < xs[node.base.min_index_x]) node.base.min_index_x = index;
      if (xs[index] > xs[node.base.max_index_x]) node.base.max_index_x = index;
      if (index > 2) {
        // TODO: This needs not be calculated on every depth...
        br_vec3_t m1 = BR_VEC3(xs[index - 1], ys[index - 1], zs[index - 1]);
        br_vec3_t m2 = BR_VEC3(xs[index - 2], ys[index - 2], zs[index - 2]);
        br_vec3_t d1 = br_vec3_sub(v, m1);
        br_vec3_t d2 = br_vec3_sub(m1, m2);
        br_vec3_t cur = br_vec3_sub(br_vec3_normalize(d1), br_vec3_normalize(d2));
        cur.x = fabsf(cur.x);
        cur.y = fabsf(cur.y);
        cur.z = fabsf(cur.z);
        node.curvature = br_vec3_add(node.curvature, cur);
      }
      if (node.base.depth > 0) {
        if (false == br_resampling_nodes_3d_push_point(nodes, node.base.child2, index, xs, ys, zs)) {
          return false;
        }
      }
      uint32_t power = br_resampling.powers[node.base.depth];
      bool split = (node_index == 0 && node.base.len_without_nans == RESAMPLING_NODE_MAX_LEN * power) ||
        (node_index != 0 && node.base.len_without_nans > RESAMPLING_NODE_MAX_LEN * power);
      if (split) {
        br_resampling_nodes_3d_t left = node;
        br_resampling_nodes_3d_t right = {0};
        br_da_push_t(br_u32, *nodes, left);
        node.base.child1 = nodes->len - 1;
        br_da_push_t(br_u32, *nodes, right);
        node.base.child2 = nodes->len - 1;
        ++node.base.depth;
      }
    }
  }
  nodes->arr[node_index] = node;
  return true;
}

static int size_t_cmp(void const* a, void const* b) {
  long long const* ap = a, *bp = b;
  return (int)(*ap - *bp);
}

static void br_resampling_node_to_vecs(br_resampling_nodes_2d_t node, bool is_end, float const* xs, float const* ys, br_vec2_t pss[12], int* out_len) {
  size_t indexies[] = {
    node.base.index_start,
    node.base.min_index_x,
    node.base.min_index_y,
    node.base.max_index_x,
    node.base.max_index_y,
    node.base.index_start + node.base.len_with_nans - (is_end ? 1 : 0),
    0
  };
  size_t indexies_len = 6;
  if (node.base.len_with_nans != node.base.len_without_nans) {
    indexies[indexies_len++] = node.base.last_nan_index;
  }
  qsort(indexies, indexies_len, sizeof(indexies[0]), &size_t_cmp);
  for (size_t i = 0; i < indexies_len; ++i) pss[i] = BR_VEC2(xs[indexies[i]], ys[indexies[i]]);
  *out_len = (int)indexies_len;
}

static void br_resampling_draw22(br_resampling_nodes_2d_allocator_t const* const nodes, size_t index, br_data_t const* const pg, br_extent_t plot_extent) {
  BR_ASSERT(pg->kind == br_data_kind_2d);
  float const* xs = br_data_series_local(*pg, 0);
  float const* ys = br_data_series_local(*pg, 1);
  br_vec2_t plot_size = plot_extent.size.vec;
  br_resampling_nodes_2d_t node = nodes->arr[index];
  if (false == br_resampling_nodes_2d_is_inside(node.base, xs, ys, plot_extent)) {
    br_line_culler_end(&pg->resampling->culler);
    return;
  }
  size_t data_len = br_data_len(*pg);
  bool is_end = data_len == node.base.index_start + node.base.len_with_nans;
  uint32_t last_index = node.base.len_with_nans + (is_end ? 0 : 1);
  if (node.base.depth == 0) {
    // This is the leaf node
    br_line_culler_push_line_strip2(&xs[node.base.index_start], &ys[node.base.index_start], last_index, &pg->resampling->culler, plot_size);
    return;
  }
  br_vec2_t ratios = br_resampling_nodes_2d_get_ratios(&node, xs, ys, plot_extent.width, plot_extent.height);
  float rmin = fminf(ratios.x, ratios.y);
  if (rmin < (node.base.depth == 1 ? pg->resampling->something : pg->resampling->something2)) {
    br_vec2_t pss[12];
    int len = 0;
    br_resampling_node_to_vecs(node, is_end, xs, ys, pss, &len);
    br_line_culler_push_line_strip(pss, (size_t)len, &pg->resampling->culler, plot_size);
  } else {
    br_resampling_draw22(nodes, node.base.child1, pg, plot_extent);
    br_resampling_draw22(nodes, node.base.child2, pg, plot_extent);
  }
}

static void br_resampling_draw32(br_resampling_t const* const res, size_t index, br_data_t const* const pg, br_cam3d_t cam) {
  BR_ASSERTF(pg->kind == br_data_kind_2d, "Kind is %d", pg->kind);
  //ZoneScopedN("br_resampling_3d");
  float const* xs = br_data_series_local(*pg, 0);
  float const* ys = br_data_series_local(*pg, 1);
  br_resampling_nodes_2d_t node = res->dd.arr[index];
  br_mat_t mvp = res->args_3d.mvp;
  if (false == br_resampling_nodes_2d_is_inside_3d(&node, xs, ys, mvp)) return;
  size_t data_len = br_data_len(*pg);
  bool is_end = data_len == node.base.index_start + node.base.len_with_nans;
  if (node.base.depth == 0) { // This is the leaf node
    br_mesh_3d_gen_line_strip3(res->args_3d, &xs[node.base.index_start], &ys[node.base.index_start], node.base.len_with_nans + (is_end ? 0 : 1));
    return;
  }
  br_vec2_t ratios = br_resampling_nodes_2d_get_ratios_3d(&node, xs, ys, mvp);
  float rmin = fminf(ratios.x, ratios.y);
  if (rmin < (node.base.depth == 1 ? res->something : res->something2 )) {
    br_vec2_t pss[12];
    int len = 0;
    br_resampling_node_to_vecs(node, is_end, xs, ys, pss, &len);
    br_mesh_3d_gen_line_strip2(res->args_3d, pss, (size_t)len);
  } else {
    br_resampling_draw32(res, node.base.child1, pg, cam);
    br_resampling_draw32(res, node.base.child2, pg, cam);
  }
}

static void br_resampling_draw33(br_resampling_t const* const res, size_t index, br_data_t const* const pg, br_cam3d_t cam) {
  BR_ASSERTF(pg->kind == br_data_kind_3d, "Kind is %d", pg->kind);
  //ZoneScopedN("br_resampling_3d");
  float const* xs = br_data_series_local(*pg, 0);
  float const* ys = br_data_series_local(*pg, 1);
  float const* zs = br_data_series_local(*pg, 2);
  br_resampling_nodes_3d_t node = res->ddd.arr[index];
  br_mat_t mvp = res->args_3d.mvp;
  br_vec3_t eye = br_anim3(br_resampling.anims, cam.eye_ah);
  br_vec3_t target = br_anim3(br_resampling.anims, cam.target_ah);
  if (false == br_resampling_nodes_3d_is_inside(&node, pg, mvp)) return;
  size_t len = br_data_len(*pg);
  bool is_end = len == node.base.index_start + node.base.len_with_nans;
  if (node.base.depth == 0) { // This is the leaf node
    size_t st = node.base.index_start;
    br_mesh_3d_gen_line_strip1(res->args_3d, &xs[st], &ys[st], &zs[st], node.base.len_with_nans + (is_end ? 0 : 1));
    return;
  }
  br_vec2_t ratios = br_resampling_nodes_3d_get_ratios(&node, pg, br_vec3_sub(target, eye));
  BR_ASSERTF(ratios.x >= 0, "ratio=%f", ratios.x);
  BR_ASSERT(ratios.y >= 0);
  float rmin = fmaxf(ratios.x, ratios.y);
  if (rmin < (node.base.depth == 1 ? pg->resampling->something2 : pg->resampling->something)) {
    // TODO: Handle line splitting on locations where nans are..
    size_t indexies[] = {
      node.base.index_start,
      node.base.min_index_x,
      node.base.min_index_y,
      node.min_index_z,
      node.base.max_index_x,
      node.base.max_index_y,
      node.max_index_z,
      node.base.index_start + node.base.len_with_nans - (is_end ? 1 : 0)
    };

    qsort(indexies, sizeof(indexies)/sizeof(indexies[0]), sizeof(indexies[0]), &size_t_cmp);
    size_t cur = indexies[0];
    for (size_t i = 1; i < 8; ++i) {
      if (cur == indexies[i]) continue;
      br_mesh_3d_gen_line(&res->args_3d, BR_VEC3(xs[cur], ys[cur], zs[cur]),  BR_VEC3(xs[indexies[i]], ys[indexies[i]], zs[indexies[i]]));
      cur = indexies[i];
    }
  } else {
    br_resampling_draw33(res, node.base.child1, pg, cam);
    br_resampling_draw33(res, node.base.child2, pg, cam);
  }
}

static inline float br_vec3_angle2(br_vec3_t v1, br_vec3_t v2) {
  float len = br_vec3_len(v1) * br_vec3_len(v2);
  float dot = br_vec3_dot(v1, v2);
  return acosf(dot/len);
}

void br_resampling_draw(br_resampling_t* res, br_data_t const* pg, br_drawable_t drawable, br_extent_t extentf) {
  double start = brpl_time();
  if (res->common.len == 0) return;
  br_camera_t cam = br_da_get(*br_resampling.cameras, drawable.camera_i);

  float thickness = br_animf(br_resampling.anims, drawable.thickness_ah);
  res->culler.args.line_thickness = thickness;

  switch (cam.kind) {
    case br_camera_2d: {
      switch (pg->kind) {
        case br_data_kind_2d: {
          br_cam2d_t cam2d = cam.cam2d;
          br_vec2d_t zoom  = br_anim2d(br_resampling.anims, cam2d.zoom_ah);
          br_vec2d_t offset= br_anim2d(br_resampling.anims, cam2d.offset_ah);

          br_extentd_t extent = BR_EXTENTI_TOD(extentf);

          br_vec2_t offsetf = br_data_v2_to_local(*pg, offset);

          res->culler.args.screen_size    = BR_VEC2_TOD(extent.size);
          res->culler.args.zoom           = br_data_zoom_to_local(*pg, zoom);
          res->culler.args.offset         = BR_VEC2_TOD(offsetf);
          res->culler.args.prev[0]        = BR_VEC2(0, 0);
          res->culler.args.prev[1]        = BR_VEC2(0, 0);

          br_resampling.shaders->line->uvs.color_uv = BR_COLOR_TO4(pg->color).xyz;
          br_extentd_t plot_rect = br_cam2d_unapply_extent(cam2d, BR_EXTENTD_TOF(extent));
          plot_rect = br_data_ex_to_local(*pg, plot_rect); 

          br_resampling_draw22(&res->dd, 0, pg, BR_EXTENTD_TOF(plot_rect));
          br_line_culler_end(&res->culler);
          br_shader_line_draw(br_resampling.shaders->line);
        } break;
        case br_data_kind_3d: BR_ASSERTF(0, "Can't have 3d data on 2d plot.."); break;
        default: BR_UNREACHABLE("Unknown data kind %d", pg->kind);
      }
    } break;
    case br_camera_3d: {
      br_cam3d_t cam3d = cam.cam3d;
      br_vec3_t target = br_anim3(br_resampling.anims, cam3d.target_ah);
      br_vec3_t eye = br_anim3(br_resampling.anims, cam3d.eye_ah);
      br_vec2_t re = (br_vec2_t) { .x = extentf.width, .y = extentf.height };
      br_mat_t model = br_data_model_mat(*pg);
      br_mat_t view = br_mat_look_at(eye, target, cam3d.up);
      br_mat_t perspective = br_mat_perspective(cam3d.fov_y, re.x / re.y, cam3d.near_plane, cam3d.far_plane);
      br_mat_t vp = br_mat_mul(view, perspective);
      br_resampling.shaders->line_3d->uvs.m_vp_uv = vp;
      br_resampling.shaders->line_3d->uvs.eye_uv = br_vec3_sub(eye, target);
      br_resampling.shaders->line_3d->uvs.color_uv = BR_COLOR_TO4(pg->color).xyz;
      res->args_3d.line_thickness = thickness;
      res->args_3d.mvp = br_mat_mul(model, vp);
      res->args_3d.model = model;
      res->args_3d.target = target;
      res->args_3d.eye = eye;

      switch (pg->kind) {
        case br_data_kind_2d: {
          br_resampling_draw32(res, 0, pg, cam3d);
        } break;
        case br_data_kind_3d: {
          br_resampling_draw33(res, 0, pg, cam3d);
        } break;
        default: BR_UNREACHABLE("Data kind: %d", pg->kind);
      }
      br_shaders_draw_all(*br_resampling.shaders);
    } break;
    default: BR_UNREACHABLE("Unknown cam kind %d", cam.kind);
  }
  res->render_time = brpl_time() - start;
  ++res->draw_count;
}

// TODO: Counting should be done in the data, not in resampling.
//       I think. Or maybe in the drawable.
// Maybe this should be normalized for all drawables: 0 - lowest culling. 1 - highest culling.
// And it should be renamed to cull_factor.
/*
void br_resampling_change_something(br_datas_t pg) {

  uint32_t draw_count = 0;
  brfl_foreach(i, pg) draw_count += pg.arr[i].resampling->draw_count;
  if (draw_count == 0) return;
  double target = 0.016 / (double)draw_count;
  brfl_foreach(i, pg) {
    if (pg.arr[i].resampling->draw_count == 0) continue;
    double delta = (pg.arr[i].resampling->render_time - target);
    double mul = 1.0 + 10.0f * (delta);

    pg.arr[i].resampling->something *= (float)mul;
    pg.arr[i].resampling->something2 *= (float)mul;
    float mins = *br_resampling.min_sampling;
    if (pg.arr[i].resampling->something < mins) pg.arr[i].resampling->something = mins;
    if (pg.arr[i].resampling->something2 < mins) pg.arr[i].resampling->something2 = mins;
    pg.arr[i].resampling->draw_count = 0;
  }
}
*/

double br_resampling_get_draw_time(br_resampling_t* res) {
  return res->render_time;
}

float br_resampling_get_something(br_resampling_t* res) {
  return res->something;
}

float br_resampling_get_something2(br_resampling_t* res) {
  return res->something2;
}

static void br_line_culler_push_point(br_line_culler_t* lc, br_vec2_t p, br_vec2_t plot_size) {
  if (BR_ISNANF(p.x)) {
    lc->has_old = false;
    return;
  }

  if (lc->has_old == false) {
    lc->old = p;
    lc->has_old = true;
    return;
  }

  br_vec2_t d =
  br_vec2_mul(
    br_vec2_div(
      br_vec2_sub(p, lc->old),
      //plot->dd.graph_rect.size.vec),
      plot_size),
    BR_VEC2D_TOF(lc->args.screen_size)
  );

  const float min_dist = *br_resampling.cull_min;
  if (fabsf(d.x) + fabsf(d.y) < min_dist) {
    lc->mid = p;
    return;
  }

  br_mesh_gen_line(&lc->args, lc->old, p);
  lc->mid = lc->old = p;
}

static void br_line_culler_push_line_strip(br_vec2_t const* points, size_t n, br_line_culler_t* lc, br_vec2_t plot_size) {
  for (size_t i = 0; i < n; ++i) {
    br_line_culler_push_point(lc, points[i], plot_size);
  }
}

static void br_line_culler_end(br_line_culler_t* lc) {
  if (false == br_vec2_eq(lc->old, lc->mid)) {
    br_mesh_gen_line(&lc->args, lc->old, lc->mid);
  }
  lc->has_old = false;
  lc->args.prev[0] = (br_vec2_t){ 0 };
  lc->args.prev[1] = (br_vec2_t){ 0 };
}

static void br_line_culler_push_line_strip2(float const* xs, float const* ys, size_t n, br_line_culler_t* lc, br_vec2_t plot_size) {
  for (size_t i = 0; i < n; ++i) {
    br_line_culler_push_point(lc, BR_VEC2(xs[i], ys[i]), plot_size);
  }
}

static inline float min4(float a, float b, float c, float d) {
  return fminf(fminf(a, b), fminf(c, d));
}

static inline float min6(float a, float b, float c, float d, float e, float f) {
  return fminf(min4(a, b, c, d), fminf(e, f));
}

static inline float max3(float a, float b, float c) {
  return fmaxf(fmaxf(a, b), c);
}

static inline float max4(float a, float b, float c, float d) {
  return fmaxf(fmaxf(a, b), fmaxf(c, d));
}

static inline float max6(float a, float b, float c, float d, float e, float f) {
  return fmaxf(max4(a, b, c, d), fmaxf(e, f));
}

static inline bool br_resampling_nodes_2d_is_inside(br_resampling_nodes_t res, float const* xs, float const* ys, br_extent_t rect) {
  if (res.len_without_nans == 0) return false;
  float minx = xs[res.min_index_x], miny = ys[res.min_index_y], maxx = xs[res.max_index_x], maxy = ys[res.max_index_y];
  return !((miny > rect.y) || (maxy < rect.y - rect.height) || (minx > rect.x + rect.width) || (maxx < rect.x));
}

static bool br_resampling_nodes_2d_is_inside_3d(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, br_mat_t mat) {
  if (res->base.len_without_nans == 0) return false;
  br_vec3_t minx = br_vec2_transform_scale(BR_VEC2(xs[res->base.min_index_x], ys[res->base.min_index_x]), mat),
            miny = br_vec2_transform_scale(BR_VEC2(xs[res->base.min_index_y], ys[res->base.min_index_y]), mat),
            maxx = br_vec2_transform_scale(BR_VEC2(xs[res->base.max_index_x], ys[res->base.max_index_x]), mat),
            maxy = br_vec2_transform_scale(BR_VEC2(xs[res->base.max_index_y], ys[res->base.max_index_y]), mat);
  float mx = min4(minx.x, miny.x, maxy.x, maxx.x);
  float Mx = max4(minx.x, miny.x, maxy.x, maxx.x);
  float my = min4(minx.y, miny.y, maxy.y, maxx.y);
  float My = max4(minx.y, miny.y, maxy.y, maxx.y);
  float Mz = max4(minx.z, miny.z, maxy.z, maxx.z);
  float quad_size = 2.1f;

  br_extent_t rect = BR_EXTENT(quad_size / -2, quad_size / -2, quad_size, quad_size);
  return Mz > 0.f && br_col_extents(rect, BR_EXTENT(mx, my, Mx - mx, My - my));
}

br_vec2_t br_resampling_nodes_2d_get_ratios(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, float screen_width, float screen_height) {
  float xr = xs[res->base.max_index_x] - xs[res->base.min_index_x], yr = ys[res->base.max_index_y] - ys[res->base.min_index_y];
  return BR_VEC2(xr / screen_width, yr / screen_height);
}

static br_vec2_t br_resampling_nodes_2d_get_ratios_3d(br_resampling_nodes_2d_t const* res, float const* xs, float const* ys, br_mat_t mvp) {
  br_vec3_t minx = br_vec2_transform_scale(BR_VEC2(xs[res->base.min_index_x], ys[res->base.min_index_x]), mvp),
            miny = br_vec2_transform_scale(BR_VEC2(xs[res->base.min_index_y], ys[res->base.min_index_y]), mvp),
            maxx = br_vec2_transform_scale(BR_VEC2(xs[res->base.max_index_x], ys[res->base.max_index_x]), mvp),
            maxy = br_vec2_transform_scale(BR_VEC2(xs[res->base.max_index_y], ys[res->base.max_index_y]), mvp);
  float mx = min4(minx.x, miny.x, maxy.x, maxx.x);
  float my = min4(minx.y, miny.y, maxy.y, maxx.y);
  float Mx = max4(minx.x, miny.x, maxy.x, maxx.x);
  float My = max4(minx.y, miny.y, maxy.y, maxx.y);
  return BR_VEC2((Mx - mx) / 2.f, (My - my) / 2.f);
}

static bool br_resampling_nodes_3d_is_inside(br_resampling_nodes_3d_t const* res, br_data_t const* data, br_mat_t mvp) {
    br_vec3_t bb_min = BR_VEC3(
        br_data_local(*data, 0, res->base.min_index_x),
        br_data_local(*data, 1, res->base.min_index_y),
        br_data_local(*data, 2, res->min_index_z)
    );
    br_vec3_t bb_max = BR_VEC3(
        br_data_local(*data, 0, res->base.max_index_x),
        br_data_local(*data, 1, res->base.max_index_y),
        br_data_local(*data, 2, res->max_index_z)
    );

    float min_x =  INFINITY;
    float max_x = -INFINITY;
    float min_y =  INFINITY;
    float max_y = -INFINITY;

    for (int i = 0; i < 8; ++i) {
        br_vec3_t corner = BR_VEC3(
            (i & 1) ? bb_max.x : bb_min.x,
            (i & 2) ? bb_max.y : bb_min.y,
            (i & 4) ? bb_max.z : bb_min.z
        );

        br_vec3_t ndc = br_vec3_transform_scale(corner, mvp);

        if (ndc.x == HUGE_VALF) return true;

        if (ndc.x >= -1.0f && ndc.x <= 1.0f &&
            ndc.y >= -1.0f && ndc.y <= 1.0f &&
            ndc.z >= -1.0f && ndc.z <= 1.0f) {
            return true;
        }

        if (ndc.x < min_x) min_x = ndc.x;
        if (ndc.x > max_x) max_x = ndc.x;
        if (ndc.y < min_y) min_y = ndc.y;
        if (ndc.y > max_y) max_y = ndc.y;
    }

    const float guard = 1.05f;
    bool visible = (max_x >= -guard && min_x <= guard &&
                    max_y >= -guard && min_y <= guard);
    return visible;
}

BR_TEST_ONLY static void br_resampling_debug_3d(br_resampling_t const* r, br_resampling_nodes_3d_t const* res, br_data_t const* data) {
  br_vec3_t minx = br_data_v3_local(*data, res->base.min_index_x),
    miny = br_data_v3_local(*data, res->base.min_index_y),
    minz = br_data_v3_local(*data, res->min_index_z),
    maxx = br_data_v3_local(*data, res->base.max_index_x),
    maxy = br_data_v3_local(*data, res->base.max_index_y),
    maxz = br_data_v3_local(*data, res->max_index_z);

  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, miny.y, minz.z), BR_VEC3(maxx.x, miny.y, minz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, miny.y, minz.z), BR_VEC3(minx.x, maxy.y, minz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, miny.y, minz.z), BR_VEC3(minx.x, miny.y, maxz.z));

  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, maxy.y, minz.z), BR_VEC3(minx.x, maxy.y, minz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, maxy.y, minz.z), BR_VEC3(maxx.x, miny.y, minz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, maxy.y, minz.z), BR_VEC3(maxx.x, maxy.y, maxz.z));


  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, maxy.y, maxz.z), BR_VEC3(maxx.x, maxy.y, maxz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, maxy.y, maxz.z), BR_VEC3(minx.x, miny.y, maxz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(minx.x, maxy.y, maxz.z), BR_VEC3(minx.x, maxy.y, minz.z));

  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, miny.y, maxz.z), BR_VEC3(minx.x, miny.y, maxz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, miny.y, maxz.z), BR_VEC3(maxx.x, maxy.y, maxz.z));
  br_mesh_3d_gen_line(&r->args_3d, BR_VEC3(maxx.x, miny.y, maxz.z), BR_VEC3(maxx.x, miny.y, minz.z));
}

static br_vec2_t br_resampling_nodes_3d_get_ratios(br_resampling_nodes_3d_t const* res, br_data_t const* data, br_vec3_t look_dir) {
  br_vec3_t minx = br_data_v3_local(*data, res->base.min_index_x),
    miny         = br_data_v3_local(*data, res->base.min_index_y),
    minz         = br_data_v3_local(*data, res->min_index_z),
    maxx         = br_data_v3_local(*data, res->base.max_index_x),
    maxy         = br_data_v3_local(*data, res->base.max_index_y),
    maxz         = br_data_v3_local(*data, res->max_index_z);
  br_vec3_t m = BR_VEC3(minx.x, miny.y, minz.z);
  br_vec3_t M = BR_VEC3(maxx.x, maxy.y, maxz.z);
  br_vec3_t diff = br_vec3_sub(M, m);

  br_vec3_t rot_axis = br_vec3_normalize(br_vec3_cross(BR_VEC3(0, 0, 1.f), look_dir));
  float angle = br_vec3_angle(BR_VEC3(0, 0, 1.f), look_dir);
  br_vec3_t nA1 = br_vec3_abs(br_vec3_rot(BR_VEC3(diff.x, 0, 0), rot_axis, angle));
  br_vec3_t nA2 = br_vec3_abs(br_vec3_rot(BR_VEC3(0, diff.y, 0), rot_axis, angle));
  br_vec3_t nA3 = br_vec3_abs(br_vec3_rot(BR_VEC3(0, 0, diff.z), rot_axis, angle));
  br_vec3_t nA = BR_VEC3(max3(nA1.x, nA2.x, nA3.x), max3(nA1.y, nA2.y, nA3.y), 0);
  br_vec3_t curv = br_vec3_scale(res->curvature, 1.f/(float)res->base.len_without_nans);
  br_vec3_t nC1 = br_vec3_abs(br_vec3_rot(BR_VEC3(curv.x, 0, 0), rot_axis, angle));
  br_vec3_t nC2 = br_vec3_abs(br_vec3_rot(BR_VEC3(0, curv.y, 0), rot_axis, angle));
  br_vec3_t nC3 = br_vec3_abs(br_vec3_rot(BR_VEC3(0, 0, curv.z), rot_axis, angle));
  br_vec3_t nC = br_vec3_add(nC1, br_vec3_add(nC2, nC3));
  return br_vec3_abs(br_vec3_mul(nC, nA)).xy;
}

