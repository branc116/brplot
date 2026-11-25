#include "src/br_plot.h"
#include "src/br_anim.h"
#include "src/br_da.h"
#include "src/br_data.h"
#include "src/br_gl.h"
#include "src/br_math.h"
#include "src/br_memory.h"
#include "src/br_resampling.h"
#include "src/br_series.h"
#include "src/br_ui.h"

static BR_THREAD_LOCAL struct {
  br_plots_t* plots;
  br_anims_t* anims;
  br_drawables_t* drawables;
} br_plot_state;

void br_plot_construct(br_plots_t* plots, br_anims_t* anims, br_drawables_t* drawables) {
  br_plot_state.plots = plots;
  br_plot_state.anims = anims;
  br_plot_state.drawables = drawables;
}

void br_plot_deinit(br_plot_t* plot) {
  brui_resizable_delete(plot->resizable_handle);
  brgl_destroy_framebuffer(plot->texture_id);
}

void br_plot_create_texture(br_plot_t* br, br_extent_t extent) {
  br->texture_id = brgl_create_framebuffer((int)extent.width, (int)extent.height);
}

int br_plot_add_drawable(int plot_i, br_drawable_t drawable) {
  br_plot_t* plot = &br_da_get(*br_plot_state.plots, plot_i);
  drawable.plot_i = plot_i;
  drawable.previous_i = plot->last_drawable_i;
  int drawable_i = brfl_push(*br_plot_state.drawables, drawable);
  if (plot->first_drawable_i == 0) {
    plot->first_drawable_i = drawable_i;
    plot->last_drawable_i  = drawable_i;
  } else {
    br_drawable_t* previous_last_drawable = &br_da_get(*br_plot_state.drawables, plot->last_drawable_i);
    previous_last_drawable->next_i = drawable_i;
    plot->last_drawable_i = drawable_i;
  }
  return drawable_i;
}

void br_plot_remove_drawable(int plot_i, int drawable_i) {
  br_plot_t* plot = &br_da_get(*br_plot_state.plots, plot_i);
  br_drawable_t drawable = br_da_get(*br_plot_state.drawables, drawable_i);
  BR_ASSERT(drawable.plot_i == plot_i);

  if (plot->last_drawable_i  == drawable_i) plot->last_drawable_i  = drawable.previous_i;
  if (plot->first_drawable_i == drawable_i) plot->first_drawable_i = drawable.next_i;
  
  if (drawable.previous_i) {
    br_drawable_t* prev = &br_da_get(*br_plot_state.drawables, drawable.previous_i);
    prev->next_i = drawable.next_i;
  }

  if (drawable.next_i) {
    br_drawable_t* next = &br_da_get(*br_plot_state.drawables, drawable.next_i);
    next->previous_i = drawable.previous_i;
  }
}

void br_plot_remove_group(br_plot_t* plot, int group_id) {
  BR_TODO("Rename this to remove drawable");
}

void br_plots_remove_group(br_plots_t plots, int group) {
  for (int i = 0; i < plots.len; ++i) {
    br_plot_remove_group(&br_da_get(plots, i), group);
  }
}

void br_plots_focus_visible(br_plots_t plots, br_datas_t const groups) {
  BR_TODO("Focus visible");
  /*
  for (int i = 0; i < plots.len; ++i) {
    br_plot_t* plot = &br_da_get(plots, i);
    if (plot->kind != br_plot_kind_2d) continue;
    br_extent_t extent = brgl_framebuffer_last_draw_extent(plot->texture_id);
    br_plot_focus_visible(plot, groups, extent);
  }
  */
}

void br_plot_focus_visible(br_plot_t* plot, br_datas_t const groups, br_extent_t ex) {
  BR_TODO("Focus visible");
  /*
  if (plot->data_info.len == 0) return;
  (void)ex;

  switch (plot->kind) {
    case br_plot_kind_2d: {
      br_bb_t bb = { 0 };
      int n = 0;
      for (int i = 0; i < plot->data_info.len; ++i) {
        br_plot_data_t di = plot->data_info.arr[i];
        if (false == br_plot_data_is_visible(di)) continue;
        br_data_t* d = br_data_get1(groups, di.group_id);
        size_t len = br_data_len(*d);
        if (n > 0) {
          if (len > 0) {
            br_bb_t this_bb = br_data_bb(*d);
            bb = br_bb_union(bb, this_bb);
            ++n;
          }
        } else {
          if (len > 0) {
            bb = br_data_bb(*d);
            ++n;
          }
        }
      }
      if (n == 0) return;

      float new_width = BR_BBW(bb);
      float new_height = BR_BBH(bb);
      bb.max_x += new_width  * .1f;
      bb.max_y += new_height * .1f;
      bb.min_x -= new_width  * .1f;
      bb.min_y -= new_height * .1f;
      new_width = BR_BBW(bb);
      new_height = BR_BBH(bb);
      br_vec2_t bl = bb.min;

      br_vec2d_t offset = BR_VEC2D(bl.x + new_width / 2.0, bl.y + new_height / 2.0);
      br_vec2d_t zoom  = BR_VEC2D(new_width, new_height);
      br_anim2d_set(br_plot_state.anims, plot->dd.offset_ah, offset);
      br_anim2d_set(br_plot_state.anims, plot->dd.zoom_ah, zoom);
    } break;
    case br_plot_kind_3d: {
      bool any = false;
      br_bb3_t bb = { 0 };
      br_vec3_t curv = { 0 };
      for (int i = 0; i < plot->data_info.len; ++i) {
        br_plot_data_t pd = br_da_get(plot->data_info, i);
        if (false == br_plot_data_is_visible(pd)) continue;
        br_data_t* data = br_data_get1(groups, pd.group_id);
        if (any) {
          for (int j = 0; j < data->serieses_len; ++j) {
            br_i32 series_handle = data->series_handles[j];
            br_series_t ser = br_serieses_get(series_handle);
            bb.min.arr[j] = br_float_min(bb.min.arr[j], (float)ser.min);
            bb.max.arr[j] = br_float_max(bb.max.arr[j], (float)ser.max);
          }
        } else {
          for (int j = 0; j < data->serieses_len; ++j) {
            br_i32 series_handle = data->series_handles[j];
            br_series_t ser = br_serieses_get(series_handle);
            bb.min.arr[j] = (float)ser.min;
            bb.max.arr[j] = (float)ser.max;
          }
          any = true;
        }
        br_vec3_t c = br_resampling_curv(data);
        curv = br_vec3_add(curv, c);
      }
      br_vec3_t center = BR_VEC3(
        (bb.min.x*.5f + bb.max.x*.5f),
        (bb.min.y*.5f + bb.max.y*.5f),
        (bb.min.z*.5f + bb.max.z*.5f)
      );
      br_anim3_set(br_plot_state.anims, plot->ddd.target_ah, center);

      br_vec3_t curv_norm = br_vec3_normalize(curv);
      br_vec3_t curv_norm_abs = br_vec3_abs(curv_norm);
      br_vec3_t curv_norm_abs_plus_one = br_vec3_add(curv_norm_abs, BR_VEC3(1,1,1));
      br_vec3_t bb_size = br_vec3_sub(bb.max, bb.min);
      br_vec3_t normal_eye_dir = bb_size;
      br_vec3_t normal_eye_dir_norm = br_vec3_normalize(normal_eye_dir);
      br_vec3_t eye_dir = br_vec3_cross(plot->ddd.up, normal_eye_dir_norm);
      br_vec3_t eye_dir_norm = br_vec3_normalize(eye_dir);
      float dist = br_float_max3(BR_VEC3_(bb_size)) * 2;
      br_vec3_t eye_target = br_vec3_scale(eye_dir_norm, dist);
      br_vec3_t eye_target_abs = br_vec3_abs(eye_target);
      br_vec3_t eye = br_vec3_add(center, eye_target_abs);
      br_anim3_set(br_plot_state.anims, plot->ddd.eye_ah, eye);
    } break;
    default: BR_UNREACHABLE("Plot kind: %d", plot->kind);
  }
  */
}

