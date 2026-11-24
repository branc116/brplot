#include "src/br_pp.h"
#include "src/br_plotter.h"
#include "src/br_plot.h"
#include "src/br_gui.h"
#include "src/br_da.h"
#include "src/br_resampling.h"
#include "src/br_q.h"
#include "src/br_permastate.h"
#include "src/br_text_renderer.h"
#include "src/br_theme.h"
#include "src/br_ui.h"
#include "src/br_gl.h"
#include "include/br_free_list_header.h"
#include "src/br_memory.h"
#include "src/br_camera.h"

#if BR_HAS_HOTRELOAD
#  include "src/desktop/hotreload.c"
#  include <pthread.h>
#endif

BR_THREAD_LOCAL static struct {
  br_plotter_t* br;
} br_plotter;

br_plotter_t* br_plotter_malloc(void) {
  br_plotter_t* br = BR_MALLOC(sizeof(br_plotter_t));
  *br = (br_plotter_t) {
    .uiw = {
      .pl = {
        .title = "brplot",
        .viewport = BR_EXTENTI(0, 0, 1280, 720),
        .opengl_version = { 3, 3 }
      }
    },
    .ui = {
      .fm_state = {
        .file_selected = -1,
        .path_id = -1,
      },
      .min_sampling = 0.001f,
      .cull_min = 0.01f,
      .default_grid_line_thickenss = 1.f,
      .dark_theme = true,
    },
  };
#if BR_HAS_HOTRELOAD
  br->hot_state.plotter = br;
#endif
  br->commands = q_malloc();
  if (NULL == br->commands) {
    LOGE("Failed to malloc command queue. Exiting...\n");
    exit(1);
  }
  return br;
}

void br_plotter_init(br_plotter_t* br) {
  br_plotter.br = br;
  br_serieses_construct(&br->serieses);
  br_resampling_construct(&br->uiw.shaders, &br->ui.min_sampling, &br->ui.cull_min, &br->uiw.anims, &br->serieses);
  br_data_construct(&br->uiw.sp, &br->uiw.anims, &br->serieses);
  br_mesh_construct(&br->uiw.shaders, &br->ui.debug, &br->uiw.theme, &br->uiw.anims);
  br_plot_construct(&br->uiw.anims);
  br->ui.default_grid_line_thickenss = 1.5f;

#if BR_HAS_HOTRELOAD
  br_hotreload_start(&br->hot_state);
#endif
  brui_window_init(&br->uiw);
  bool read_editor = false;
  if (!br->uiw.pl.is_recording && !br->uiw.pl.is_replaying) read_editor = brps_editor_read(br, NULL);
  if (read_editor) {
    if (0 != br->ui.font_path_id)    brtr_font_load(brsp_get(br->uiw.sp, br->ui.font_path_id));
    if (0 != br->ui.project_path_id) brps_project_read(br, brsp_cstr(&br->uiw.sp, br->ui.project_path_id));
  } else {
    br->ui.menu_extent_handle = brui_resizable_new(&br->uiw.resizables, BR_EXTENT(10, 40, 160, (float)br->uiw.pl.viewport.height/2.f), 0);
    br_theme_dark(&br->uiw.theme);
    br_theme_reset_ui(&br->uiw.theme);
  }
  if (br->ui.multisampling) brgl_enable_multisampling();
  else                      brgl_disable_multisampling();
}

void br_plotter_deinit(br_plotter_t* br) {
  br_read_input_stop();
  brps_editor_write(br, NULL);
  for (int i = 0; i < br->plots.len; ++i) {
    br_plot_deinit(&br_da_get(br->plots, i));
  }
  br_datas_deinit(&br->groups);
  BR_FREE(br->plots.arr);
  br_dagens_free(&br->dagens);
  brui_window_deinit(&br->uiw);
  LOGI("Plotter deinited");
}

void br_plotter_free(br_plotter_t* br) {
  for (size_t i = 0; i < br->ui.fm_state.cur_dir.len; ++i) {
    br_str_free(br->ui.fm_state.cur_dir.arr[i].name);
  }
  br_str_free(br->ui.fm_state.cur_dir.cur_dir);
  br_str_free(br->ui.fm_state.cur_dir.last_good_dir);
  br_da_free(br->ui.fm_state.cur_dir);
  q_free(br->commands);
  br_scrach_finish();
  //BR_FREE(br);
  LOGI("Plotter freed");
}

void br_plotter_one_iter(br_plotter_t* br) {
  BR_PROFILE_FRAME_MARK();
  BR_MEMORY_FRAME();
  br_plotter_update(br);
}

br_camera_t br_plot_active_camera(br_plotter_t* br, int plot_i) {
  br_plot_t plot = br_da_get(br->plots, plot_i);
  br_drawable_t drawable = br_da_get(br->drawables, plot.first_drawable_i);
  br_camera_t cam = br_da_get(br->cameras, drawable.camera_i);
  return cam;
}

void br_plotter_update(br_plotter_t* br) {
  brpl_event_t ev = brui_event_next(&br->uiw);
  br_anims_t* anims = &br->uiw.anims;
  while (ev.kind != brpl_event_none) {
    switch (ev.kind) {
      case brpl_event_key_press: {
        if (ev.key == BR_KEY_ESCAPE) {
          br->action.active = br_plotter_entity_none;
        } else {
          if (br->action.active == br_plotter_entity_none ||
              br->action.active == br_plotter_entity_plot) {
            switch (ev.key) {
              case BR_KEY_2: {
                br_plotter_switch_2d(br);
              } break;
              case BR_KEY_3: {
                br_plotter_switch_3d(br);
              } break;
              case BR_KEY_C: {
                if (br->hovered.active == br_plotter_entity_plot) {
                  if (br->uiw.key.shift_down) br_plotter_datas_deinit_in_plot(br, br->hovered.plot_id);
                  else                        br_plotter_datas_empty_in_plot(br, br->hovered.plot_id);
                } else {
                  if (br->uiw.key.shift_down) br_plotter_datas_deinit(br);
                  else                        br_datas_empty(br->groups);
                }
              } break;
              case BR_KEY_F: {
                switch (br->hovered.active) {
                  case br_plotter_entity_plot: {
                    br_plot_t* plot = &br_da_get(br->plots, br->action.plot_id);
                    br_extent_t ex = brgl_framebuffer_last_draw_extent(plot->texture_id);
                    if (br->uiw.key.ctrl_down) br_plot_focus_visible(plot, br->groups, ex);
                    else                       plot->follow = !plot->follow;
                  } break;
                  default: break;
                }
              } break;
              case BR_KEY_H: {
                br->ui.help.show = !br->ui.help.show;
              } break;
              case BR_KEY_G: {
                br->ui.debug = !br->ui.debug;
              } break;
              case BR_KEY_R: {
                if (br->hovered.active == br_plotter_entity_plot) {
                  br_plot_t* plot = &br_da_get(br->plots, br->hovered.plot_id);
                  br_camera_t camera = br_plot_active_camera(br, br->hovered.plot_id);
                  plot->follow = false;
                  if (camera.kind == br_camera_2d) {
                    if (!br->uiw.key.ctrl_down) br_anim2d_set(anims, camera.cam2d.zoom_ah, BR_VEC2D(1.f, 1.f));
                    if (!br->uiw.key.ctrl_down) br_anim2d_set(anims, camera.cam2d.offset_ah, BR_VEC2D(0.f, 0.f));
                  } else if (camera.kind == br_camera_3d) {
                    br_anim3_set(anims, camera.cam3d.eye_ah, BR_VEC3(0, 0, 100));
                    br_anim3_set(anims, camera.cam3d.target_ah, BR_VEC3(0, 0, 0));
                  }
                }
              } break;
              case BR_KEY_T: {
                br_datas_add_test_points(&br->groups);
              } break;
              case BR_KEY_S: {
                if (br->uiw.key.ctrl_down) {
                  brps_project_write(br, brsp_cstr(&br->uiw.sp, br->ui.project_path_id));
                }
              } break;
            }
          } else if (br->action.active == br_plotter_entity_text_input) {
            switch (ev.key) {
              case BR_KEY_TAB: {
                // TODO: Hosting out brui so this should be handled differently 
//                if (ta->id == br->ui.fm_state.path_id) {
//                  if (br->uiw.key.ctrl_down) {
//                    if (br->ui.fm_state.select_index > 0) --br->ui.fm_state.select_index;
//                  } else {
//                    if (br->ui.fm_state.select_index < (int)br->ui.fm_state.cur_dir.len) ++br->ui.fm_state.select_index;
//                  }
//                  br->ui.fm_state.has_tabed = true;
//                }
              } break;
              case BR_KEY_ENTER: {
//                if (ta->id == br->ui.fm_state.path_id) {
//                  br->ui.fm_state.has_entered = true;
//                }
              } break;
              default: break;
            }
          }
        }
      } break;
      case brpl_event_mouse_press: {
        if (ev.mouse_key == 3) br->action = br->hovered;
      } break;
      case brpl_event_mouse_release: {
        br->action.active = br_plotter_entity_none;
      } break;
      case brpl_event_mouse_move: {
        if (br->uiw.time.now - br->uiw.touch_points.last_touch_time < 1) break;
        if (false == br->uiw.pl.active) break;
        if (false == br->uiw.mouse.dragging_right) break;

        if (br->action.active == br_plotter_entity_plot) {
          br_plot_t* plot = &br_da_get(br->plots, br->action.plot_id);
          br_extent_t ex = brgl_framebuffer_last_draw_extent(plot->texture_id);
          br_camera_t cam = br_plot_active_camera(br, br->action.plot_id);

          plot->follow = false;
          switch (cam.kind) {
            case br_camera_2d: {
              br_cam2d_move(cam.cam2d, br->uiw.mouse.delta, ex.size);
            } break;
            case br_camera_3d: {
              float speed = (float)br->uiw.time.frame / 2.f;
              br_vec3_t eye = br_anim3_get_target(anims, cam.cam3d.eye_ah);
              br_vec3_t target = br_anim3_get_target(anims, cam.cam3d.target_ah);
              br_vec3_t zeroed = br_vec3_sub(eye, target);
              br_vec3_t zero_dir = br_vec3_normalize(zeroed);
              br_vec3_t right = br_vec3_normalize(br_vec3_cross(cam.cam3d.up, zero_dir));
              br_vec2_t m = br->uiw.mouse.delta;
              br_vec2_t md = br_vec2_scale(BR_VEC2(m.x, m.y), -speed);
              br_vec3_t rotated_up = br_vec3_rot(zeroed, cam.cam3d.up, md.x*0.5f);
              br_vec3_t rotated_right = br_vec3_rot(rotated_up, right, md.y*0.5f);
              float horizontal_factor = fabsf(br_vec3_dot(br_vec3_normalize(rotated_right), cam.cam3d.up));
              if (horizontal_factor > 0.94f) br_anim3_set(anims, cam.cam3d.eye_ah, br_vec3_add(rotated_up,    target));
              else                           br_anim3_set(anims, cam.cam3d.eye_ah, br_vec3_add(rotated_right, target));
            } break;
            default: BR_TODO("Camera: %d", cam.kind); break;
          }
        }
      } break;
      case brpl_event_mouse_scroll: {
        if (br->action.active != br_plotter_entity_none) break;
        if (br->hovered.active == br_plotter_entity_plot) {
          br_plot_t* plot = &br_da_get(br->plots, br->action.plot_id);
          br_extent_t ex = brgl_framebuffer_last_draw_extent(plot->texture_id);
          br_camera_t cam = br_plot_active_camera(br, br->action.plot_id);

          plot->follow = false;
          switch (cam.kind) {
            case br_camera_2d: {
              br_vec2_t zoom = BR_VEC2(-ev.vec.y*2, -ev.vec.y*2);
              if (br->uiw.key.down[BR_KEY_X]) zoom.y = 0.f;
              if (br->uiw.key.down[BR_KEY_Y]) zoom.x = 0.f;
              br_cam2d_zoom(cam.cam2d, zoom, br->uiw.mouse.pos, ex);
            } break;
            case br_camera_3d: {
              float mw_scale = (1.0f + (float)br->uiw.time.frame*ev.vec.y*3.0f);
              br_vec3_t eye = br_anim3(anims, cam.cam3d.eye_ah);
              br_vec3_t target = br_anim3(anims, cam.cam3d.target_ah);
              br_vec3_t zeroed = br_vec3_sub(eye, target);
              br_vec3_t zero_dir = br_vec3_normalize(zeroed);
              float len = br_vec3_len(zeroed);
              len /= mw_scale;
              br_anim3_set(anims, cam.cam3d.eye_ah, br_vec3_add(target, br_vec3_scale(zero_dir, len)));
            } break;
            default: BR_TODO("Camera: %d", cam.kind); break;
          }
        }
      } break;
      case brpl_event_frame_next: {
        int found_plot = -1;
        for (int j = 0; j < br->plots.len; ++j) {
          br_plot_t plot = br_da_get(br->plots, j);
          if (plot.resizable_handle == brui_resizable_active()) {
            br->hovered.active = br_plotter_entity_plot;
            found_plot = j;
          }
        }

        if (br->action.active == br_plotter_entity_none) {
          if (found_plot > -1) {
            br->hovered.plot_id = found_plot;
            if (br->hovered.active == br_plotter_entity_plot) {
              br_plot_t plot = br_da_get(br->plots, found_plot);
              br_drawable_t first_drawable = br_da_get(br->drawables, plot.first_drawable_i);
              br_camera_t camera = br_da_get(br->cameras, first_drawable.camera_i);
              switch (camera.kind) {
                case br_camera_2d: {
                  br_vec2_t zoom = { 0 };
                  if (br->uiw.key.down[BR_KEY_X]) {
                    if (br->uiw.key.ctrl_down) zoom.x += -1.f;
                    if (br->uiw.key.shift_down) zoom.x += 1.f;
                  }
                  if (br->uiw.key.down[BR_KEY_Y]) {
                    if (br->uiw.key.ctrl_down) zoom.y += -1.f;
                    if (br->uiw.key.shift_down) zoom.y += 1.f;
                  }
                  zoom.x *= 60.f*(float)br->uiw.time.frame;
                  zoom.y *= 60.f*(float)br->uiw.time.frame;
                  br_extent_t ex = brgl_framebuffer_last_draw_extent(plot.texture_id);
                  br_cam2d_zoom(camera.cam2d, zoom, br->uiw.mouse.pos, ex);
                } break;
                case br_camera_3d: {
                  br_cam3d_t cam3d = camera.cam3d;
                  br_vec3_t eye = br_anim3_get_target(anims, cam3d.eye_ah);
                  br_vec3_t target = br_anim3_get_target(anims, cam3d.target_ah);
                  br_vec3_t zeroed = br_vec3_sub(eye, target);
                  br_vec3_t zero_dir = br_vec3_normalize(zeroed);
                  br_vec3_t right = br_vec3_normalize(br_vec3_cross(cam3d.up, zero_dir));
                  br_vec3_t delta = { 0 };
                  float speed = 10.f;
                  float dt = (float)br->uiw.time.frame;
                  if (br->uiw.key.ctrl_down) speed *= 0.1f;
                  if (br->uiw.key.shift_down) speed *= 10.f;
                  if (br->uiw.key.down[BR_KEY_W]) delta = br_vec3_scale(zero_dir, -dt*speed);
                  if (br->uiw.key.down[BR_KEY_S]) delta = br_vec3_add(delta, br_vec3_scale(zero_dir, dt*speed));
                  if (br->uiw.key.down[BR_KEY_A]) delta = br_vec3_add(delta, br_vec3_scale(right, -dt*speed));
                  if (br->uiw.key.down[BR_KEY_D]) delta = br_vec3_add(delta, br_vec3_scale(right, dt*speed));
                  if (br->uiw.key.down[BR_KEY_Q]) delta = br_vec3_add(delta, br_vec3_scale(cam3d.up, -dt*speed));
                  if (br->uiw.key.down[BR_KEY_E]) delta = br_vec3_add(delta, br_vec3_scale(cam3d.up, dt*speed));
                  br_anim3_set(anims, cam3d.target_ah, br_vec3_add(target, delta));
                  br_anim3_set(anims, cam3d.eye_ah, br_vec3_add(eye, delta));
                } break;
                default: BR_TODO("Camera %d", camera.kind); break;
              }
            }
          } else {
            br->hovered.active = br_plotter_entity_ui;
          }
        }
        brui_frame_start(&br->uiw);
          br_plotter_draw(br);
          br_dagens_handle(&br->groups, &br->dagens, &br->plots, brpl_time() + 0.010);
          handle_all_commands(br, br->commands);
          br_plotter_frame_end(br);
          if (brui_action()->kind == brui_action_sliding) {
            br->action.active = br_plotter_entity_ui;
          } else if (brui_action()->kind == brui_action_typing) {
            br->action.active = br_plotter_entity_text_input;
          }
          for (int i = 0; i < br->callbacks.len; ++i) {
            br_plotter_callback_t cb = br_da_get(br->callbacks, i);
            cb.function(br, cb.user_data);
          }
        brui_frame_end(&br->uiw);
        return;
      } break;
      case brpl_event_touch_update: {
        br->uiw.touch_points.last_touch_time = br->uiw.time.now;
        brpl_touch_point_t* tpp = NULL;
        brfl_foreach(i, br->uiw.touch_points) {
          brpl_touch_point_t tp = br->uiw.touch_points.arr[i];
          if (tp.id != ev.touch.id) continue;
          tpp = &br->uiw.touch_points.arr[i];
        }
        if (tpp == NULL) break;
        if (br->hovered.active == br_plotter_entity_plot) {
          br_plot_t* plot = &br_da_get(br->plots, br->hovered.plot_id);
          br_extent_t ex = brgl_framebuffer_last_draw_extent(plot->texture_id);
          br_camera_t camera = br_plot_active_camera(br, br->hovered.plot_id);

          plot->follow = false;
          switch (camera.kind) {
            case br_camera_2d: {
              if (br->uiw.touch_points.free_len == 1) {
                br_vec2_t delta = br_vec2_sub(ev.touch.pos, tpp->pos);
                br_cam2d_move(camera.cam2d, delta, ex.size);
                tpp->pos = ev.touch.pos;
              } else if (br->uiw.touch_points.free_len == 2) {
                brpl_touch_point_t* other = NULL;
                brfl_foreach(i, br->uiw.touch_points) {
                  brpl_touch_point_t tp = br->uiw.touch_points.arr[i];
                  if (tp.id == ev.touch.id) continue;
                  other = &br->uiw.touch_points.arr[i];
                }
                if (NULL == other) break;
                br_vec2d_t middle_old = { 0 };
                // Handle Zoom
                {
                  br_vec2d_t pa = br_cam2d_unapply(camera.cam2d, tpp->pos, ex);
                  br_vec2d_t pb = br_cam2d_unapply(camera.cam2d, other->pos, ex);
                  br_vec2d_t pc = br_cam2d_unapply(camera.cam2d, ev.touch.pos, ex);
                  middle_old = br_vec2d_add(br_vec2d_scale(pa, 0.5f), br_vec2d_scale(pb, 0.5f));
                  float old_len = br_vec2_dist(BR_VEC2D_TOF(pb), BR_VEC2D_TOF(pa));
                  float new_len = br_vec2_dist(BR_VEC2D_TOF(pb), BR_VEC2D_TOF(pc));
                  float zoom = old_len/new_len;
                  br_vec2d_t z = br_anim2d_get_target(anims, camera.cam2d.zoom_ah);
                  br_anim2d_set(anims, camera.cam2d.zoom_ah, br_vec2d_scale(z, zoom));
                }
                // Handle offset
                {
                  br_vec2d_t pb = br_cam2d_unapply(camera.cam2d, other->pos, ex);
                  br_vec2d_t pc = br_cam2d_unapply(camera.cam2d, ev.touch.pos, ex);
                  br_vec2d_t middle_new = br_vec2d_add(br_vec2d_scale(pb, 0.5f), br_vec2d_scale(pc, 0.5f));
                  br_vec2d_t delta = br_vec2d_sub(middle_new, middle_old);
                  br_vec2d_t new_offset = br_vec2d_sub(br_anim2d_get_target(anims, camera.cam2d.offset_ah), delta);
                  br_anim2d_set(anims, camera.cam2d.offset_ah, new_offset);
                }
                tpp->pos = ev.touch.pos;
              }
            } break;
            case br_camera_3d: {
              BR_LOGW("3d touch not implmented :/");
            } break;
            default: BR_TODO("Camera: %d", camera.kind); break;
          }
        }
      } break;
      case brpl_event_touch_end: {
        br->uiw.touch_points.last_touch_time = br->uiw.time.now;
        int to_remove = -1;
        brfl_foreach(i, br->uiw.touch_points) {
          brpl_touch_point_t tp = br->uiw.touch_points.arr[i];
          if (tp.id != ev.touch.id) continue;
          to_remove = i;
          break;
        }
        if (to_remove >= 0) {
          brpl_touch_point_t point = br_da_get(br->uiw.touch_points, to_remove);
          brfl_remove(br->uiw.touch_points, to_remove);
          double diff = br->uiw.time.now - br->uiw.touch_points.last_free_time;
          if (br->uiw.touch_points.free_len == 0) {
            if (diff < 0.5) {
              br->uiw.mouse.pos = ev.pos;
              brui_resizable_mouse_move(&br->uiw.resizables, point.pos);
              brui_resizable_mouse_pressl(&br->uiw.resizables, point.pos, br->uiw.key.ctrl_down);
              brui_resizable_mouse_releasel(point.pos);
            }
            br->uiw.touch_points.last_free_time = br->uiw.time.now;
          }
        }
      } break;
      default: break;
    }
    ev = brui_event_next(&br->uiw);
  }
}

void br_plotter_resize(br_plotter_t* br, float width, float height) {
  (void)br; (void)width; (void)height;
  BR_TODO("br_plotter_resize");
  //brtl_window_size_set((int)width, (int)height);
}

br_datas_t* br_plotter_get_br_datas(br_plotter_t* br) {
  return &br->groups;
}

void br_plotter_switch_2d(br_plotter_t* br) {
  BR_TODO("Idk.. fix this");
  /*
  for (int i = 0; i < br->plots.len; ++i) {
    if (br->plots.arr[i].kind != br_plot_kind_2d) continue;
    brui_resizable_show(br->plots.arr[i].resizable_handle, true);
    brui_resizable_move_on_top(&br->uiw.resizables, br->plots.arr[i].resizable_handle);
    return;
  }
  br_plotter_add_plot_2d(br);
  */
}

void br_plotter_switch_3d(br_plotter_t* br) {
  BR_TODO("Idk.. fix this");
  /*
  for (int i = 0; i < br->plots.len; ++i) {
    if (br->plots.arr[i].kind != br_plot_kind_3d) continue;
    brui_resizable_show(br->plots.arr[i].resizable_handle, true);
    brui_resizable_move_on_top(&br->uiw.resizables, br->plots.arr[i].resizable_handle);
    return;
  }
  br_plotter_add_plot_3d(br);
  */
}

int br_plotter_add_camera(br_plotter_t* br, br_camera_kind_t kind) {
  br_camera_t cam = {0};
  switch (kind) {
    case br_camera_2d: {
#if defined(__EMSCRIPTEN__)
      float def_zoom = 10.f;
#else
      float def_zoom = 1.f;
#endif
      cam.kind = br_camera_2d;
      cam.cam2d.zoom_ah = br_anim2d_new(&br->uiw.anims, BR_VEC2D(def_zoom, def_zoom), BR_VEC2D(def_zoom, def_zoom));
      cam.cam2d.offset_ah = br_anim2d_new(&br->uiw.anims, BR_VEC2D(0,0), BR_VEC2D(0,0));
    } break;
    case br_camera_3d: {
      cam.cam3d.eye_ah = br_anim3_new(&br->uiw.anims, BR_VEC3(0, 0, 0), BR_VEC3(0, 0, 100));
      br_anim_slerp(&br->uiw.anims, cam.cam3d.eye_ah, true);
      cam.cam3d.target_ah = br_anim3_new(&br->uiw.anims, BR_VEC3(0, 0, 0), BR_VEC3(0, 0, 0));
      cam.cam3d.up = BR_VEC3(0, 1, 0);
      cam.cam3d.fov_y = 1.f;
      cam.cam3d.near_plane = 0.1f;
      cam.cam3d.far_plane = 1e3f;
    } break;
    default: {
      BR_TODO("Cam: %d", kind);
    }
  }
  int camera_i = brfl_push(br->cameras, cam);
  return camera_i;
}

int br_plotter_add_plot_2d(br_plotter_t* br) {
  float padding = 4.f;
  br_size_t window_size = BR_SIZEI_TOF(br->uiw.pl.viewport.size);
  br_extent_t ex = BR_EXTENT(padding, padding, window_size.width - padding*2, window_size.height - padding*2);
  br_anims_t* anims = &br->uiw.anims;
  br_drawable_t drawable = {
    .highlight_thickness_ah = br_animf_new(anims, 2.f, 2.f),
    .thickness_ah = br_animf_new(anims, 0.5f, 0.5f),
    .camera_i = br_plotter_add_camera(br, br_camera_2d),
    .kind = br_drawable_grid,
    .visible_ah = br_animf_new(anims, 1, 1),
  };
  int drawable_i = brfl_push(br->drawables, drawable);
  br_plot_t plot = {
    .first_drawable_i = drawable_i,
  };
  br_plot_create_texture(&plot, ex);
  plot.resizable_handle = brui_resizable_new2(&br->uiw.resizables, ex, 0, (brui_resizable_t) { .tag = 100, .title_enabled = true });
#if defined(__EMSCRIPTEN__)
  brui_resizable_maximize(plot.resizable_handle, true);
#endif
  plot.menu_resizable_handle = brui_resizable_new2(&br->uiw.resizables, BR_EXTENT(0, 0, 300, ex.height), plot.resizable_handle, (brui_resizable_t) { .tag = 101 });
  brui_resizable_show(plot.menu_resizable_handle, false);
  plot.legend_resizable_handle = brui_resizable_new2(&br->uiw.resizables, BR_EXTENT(ex.width - 110, 10, 100, 60), plot.resizable_handle, (brui_resizable_t) { .tag = 102 });
  br_da_push_t(int, (br->plots), plot);
  return br->plots.len - 1;
}

typedef struct {
  float l, r;
  float thick;
} br_mesh_line_thick;

int get_points(int n, br_mesh_line_thick* arr, double to, double from, double extent, double line_thickness) {
  double diff = fabs(to - from);
  double real_exp = log10(diff / 2.f);
  double exp = floor(real_exp);
  double base = pow(10.0, exp);
  double start = floor(from / base) * base;
  n = br_i_min((int)(diff / base) + 3, n);
  double thickness_base = 2.0 - n / 20.0;
  if (thickness_base < 1.0) thickness_base = 1.0;
  for (int i = 0; i < n; ++i) {
    double cur = start + i*base;
    double thick = thickness_base;
    double higher = fabs(cur / (base * 10));
    if (fabs(higher - round(higher)) < 0.01) thick = 5.0;

    double from_start = cur - from;
    double uv = 2.0 * from_start / diff - 1.0;
    double thick_real = 14.0/extent * line_thickness;
    double l = uv - thick_real;
    double r = uv + thick_real;
    arr[i] = (br_mesh_line_thick) { .l = (float)l, .r = (float)r, .thick = (float)thick };
  }
  return n;
}

static void br_mesh_grid_3d_line_draw2(br_vec3_t p1, br_vec3_t p2, br_vec3_t eye, br_vec3_t color, float far_plane, br_vec3_t normal) {
  (void)far_plane;
  br_vec3_t diff = br_vec3_sub(p2, p1);
  float dist1 = br_vec3_dist(eye, p1);
  float dist2 = br_vec3_dist(eye, p2);
  float thick1 =  dist1 * 0.002f;
  float thick2 =  dist2 * 0.002f;
  br_vec3_t r1 = br_vec3_normalize(br_vec3_cross(br_vec3_sub(eye, p1), diff));
  br_vec3_t r2 = br_vec3_normalize(br_vec3_cross(br_vec3_sub(eye, p2), diff));
  br_vec3_t bl = br_vec3_add(br_vec3_scale(r1, -thick1), p1);
  br_vec3_t br = br_vec3_add(br_vec3_scale(r1, thick1), p1);
  br_vec3_t tr = br_vec3_add(br_vec3_scale(r2, thick2), p2);
  br_vec3_t tl = br_vec3_add(br_vec3_scale(r2, -thick2), p2);
  br_shader_grid_3d_push_quad(br_plotter.br->uiw.shaders.grid_3d, (br_shader_grid_3d_el_t[4]) {
      { .pos = BR_VEC4_31(bl, -1), .normal = normal, .color = color },
      { .pos = BR_VEC4_31(br,  1), .normal = normal, .color = color },
      { .pos = BR_VEC4_31(tr,  1), .normal = normal, .color = color },
      { .pos = BR_VEC4_31(tl, -1), .normal = normal, .color = color },
  });
}

static void br_mesh_grid_3d_line_draw(br_vec3_t p1, br_vec3_t p2, br_vec3_t eye, br_vec3_t color, float far_plane, br_vec3_t normal) {
  br_vec3_t diff = br_vec3_sub(p2, p1);
  float diff_sq = br_vec3_dot(diff, diff);
  if (diff_sq < 1e-6f) return;  // Degenerate line
  br_vec3_t to_eye_p1 = br_vec3_sub(eye, p1);
  float t = br_vec3_dot(to_eye_p1, diff) / diff_sq;
  t = fmaxf(0.0f, fminf(1.0f, t));
  br_vec3_t closest = br_vec3_add(p1, br_vec3_scale(diff, t));

  br_mesh_grid_3d_line_draw2(p1, closest, eye, color, far_plane, normal);
  br_mesh_grid_3d_line_draw2(closest, p2, eye, color, far_plane, normal);
}

static void br_mesh_grid_3d_draw(br_vec3_t normal, br_vec3_t up, br_size_t size, br_vec3_t eye, br_vec3_t origin, br_vec2_t base, br_vec3_t color) {
  br_vec3_t right = br_vec3_normalize(br_vec3_cross(normal, up));
  br_vec3_t start = origin;
  br_vec2_t n = br_vec2_div(size.vec, base);
  start = br_vec3_sub(start, br_vec3_scale(up, size.height/2));
  start = br_vec3_sub(start, br_vec3_scale(right, size.width/2));
  for (int i = 1; i < (int)n.x; ++i) {
    br_vec3_t p1 = br_vec3_add(start, br_vec3_scale(right, ((float)i)*base.x));
    br_vec3_t p2 = br_vec3_add(p1, br_vec3_scale(up, size.height));
    br_mesh_grid_3d_line_draw(p1, p2, eye, color, 1000.f, normal);
  }
  for (int i = 1; i < (int)n.y; ++i) {
    br_vec3_t p1 = br_vec3_add(start, br_vec3_scale(up, ((float)i)*base.y));
    br_vec3_t p2 = br_vec3_add(p1, br_vec3_scale(right, size.width));
    br_mesh_grid_3d_line_draw(p1, p2, eye, color, 1000.f, normal);
  }
}

void br_plotter_grid_draw(br_plotter_t* plotter, int drawable_i, br_u32 texture_id) {
#define BR_MESH_LINE_THICK_N 32
  br_mesh_line_thick line_thicks[BR_MESH_LINE_THICK_N];
  br_extent_t ex = brgl_framebuffer_last_draw_extent(texture_id);
  br_shaders_t* shaders = &plotter->uiw.shaders;
  br_drawable_t drawable = br_da_get(plotter->drawables, drawable_i);
  br_camera_t camera = br_da_get(plotter->cameras, drawable.camera_i);
  br_theme_t theme = plotter->uiw.theme;
  br_anims_t* anims = &plotter->uiw.anims;
  switch (camera.kind) {
    case br_camera_2d: {
      BR_PROFILE("grid_draw_2d") {
        br_shader_grid_t* grid = shaders->grid;
        br_cam2d_t cam = camera.cam2d;
        grid->uvs.bg_color_uv = BR_COLOR_TO4(theme.colors.plot_bg);
        grid->uvs.lines_color_uv = BR_COLOR_TO4(theme.colors.grid_lines);
        br_vec2d_t from = br_cam2d_unapply(cam, BR_VEC2(ex.x, ex.y + ex.height), ex);
        br_vec2d_t to = br_cam2d_unapply(cam, BR_VEC2(ex.x + ex.width, ex.y), ex);
        float thickness = br_animf(anims, drawable.thickness_ah);
        {
          int n = get_points(BR_MESH_LINE_THICK_N, line_thicks, to.x, from.x, ex.width, thickness);
          for (int i = 0; i < n; ++i) {
            float thick = line_thicks[i].thick;
            float l = line_thicks[i].l;
            float r = line_thicks[i].r;
            br_shader_grid_push_quad(grid, (br_shader_grid_el_t[4]) {
                { .vert = BR_VEC3(l,  1.f, -1.f/thick) },
                { .vert = BR_VEC3(r,  1.f,  1.f/thick) },
                { .vert = BR_VEC3(r, -1.f,  1.f/thick) },
                { .vert = BR_VEC3(l, -1.f, -1.f/thick) },
            });
          }
        }
        {
          int n = get_points(BR_MESH_LINE_THICK_N, line_thicks, to.y, from.y, ex.height, thickness);
          for (int i = 0; i < n; ++i) {
            float thick = line_thicks[i].thick;
            float d = line_thicks[i].l;
            float u = line_thicks[i].r;
            br_shader_grid_push_quad(grid, (br_shader_grid_el_t[4]) {
                { .vert = BR_VEC3(-1.f, u, -1.f/thick) },
                { .vert = BR_VEC3( 1.f, u, -1.f/thick) },
                { .vert = BR_VEC3( 1.f, d,  1.f/thick) },
                { .vert = BR_VEC3(-1.f, d,  1.f/thick) },
            });
          }
        }
      }
    } break;
    case br_camera_3d: {
      BR_PROFILE("grid_draw_3d") {
        br_cam3d_t cam = camera.cam3d;
        br_vec3_t eye = br_anim3(anims, cam.eye_ah);
        br_vec3_t target = br_anim3(anims, cam.target_ah);
        br_vec2_t re = (br_vec2_t) { .x = ex.width, .y = ex.height };
        br_mat_t per = br_mat_perspective(cam.fov_y, re.x / re.y, cam.near_plane, cam.far_plane);
        br_mat_t look = br_mat_look_at(eye, target, cam.up);
        br_mat_t mvp = br_mat_mul(look, per);
        shaders->grid_3d->uvs.m_mvp_uv = mvp;
        shaders->grid_3d->uvs.bg_color_uv = BR_COLOR_TO4(theme.colors.plot_bg).xyz;
        shaders->grid_3d->uvs.eye_uv = eye;
        shaders->grid_3d->uvs.target_uv = target;
        br_vec3_t color = BR_COLOR_TO4(theme.colors.grid_lines).xyz;
        static float angle = 0;
        //angle += 0.01;
        br_mesh_grid_3d_draw(br_vec3_rot(BR_VEC3(0, 0, 1), BR_VEC3(1, 0, 0), angle), br_vec3_rot(BR_VEC3(0, 1, 0), BR_VEC3(1, 0, 0), angle), BR_SIZE(100, 100), eye, BR_VEC3(0, 0, 0), BR_VEC2(10, 10), color);
        br_mesh_grid_3d_draw(br_vec3_rot(BR_VEC3(0, 1, 0), BR_VEC3(1, 0, 0), angle), br_vec3_rot(BR_VEC3(0, 0, 1), BR_VEC3(1, 0, 0), angle), BR_SIZE(100, 100), eye, BR_VEC3(0, 0, 0), BR_VEC2(10, 10), color);
        br_mesh_grid_3d_draw(br_vec3_rot(BR_VEC3(1, 0, 0), BR_VEC3(1, 0, 0), angle), br_vec3_rot(BR_VEC3(0, 1, 0), BR_VEC3(1, 0, 0), angle), BR_SIZE(100, 100), eye, BR_VEC3(0, 0, 0), BR_VEC2(10, 10), color);
      }
    } break;
    default: BR_UNREACHABLE("camera kind: %d", camera.kind);
  }
}

void br_plotter_plot_draw(br_plotter_t* plotter, int plot_i) {
  br_plot_t plot = br_da_get(plotter->plots, plot_i);

  br_extent_t texture_extent = brgl_framebuffer_last_draw_extent(plot.texture_id);
  int drawable_i = plot.first_drawable_i;
  br_drawable_t drawable = br_da_get(plotter->drawables, drawable_i);

  bool has_more = true;
  while (has_more) {
    switch (drawable.kind) {
      case br_drawable_free: has_more = false; break;
      case br_drawable_data: {
        br_data_t const* g = br_data_get1(plotter->groups, drawable.group_id);
        br_resampling_draw(g->resampling, g, drawable, texture_extent);
      } break;
      case br_drawable_grid: {
        br_plotter_grid_draw(plotter, drawable_i, plot.texture_id);
      } break;
      case br_drawable_grid_numbers: {
        BR_TODO("Numbers");
      } break;
      default: {
        BR_TODO("Drawable %d", drawable.kind);
      } break;
    }
  }
}


int br_plotter_add_plot_3d(br_plotter_t* br) {
  float padding = 4;
  br_extent_t ex = BR_EXTENT(padding, padding, (float)(br->uiw.pl.viewport.width) - 2.f * padding, (float)(br->uiw.pl.viewport.height) - 2.f * padding);
  br_plot_t plot = {
    .follow = false,
    .ddd =  {
      .up = BR_VEC3(0, 1, 0),
      .fov_y = 1,
      .near_plane = 0.1f,
      .far_plane = 1e3f,
    }
  };
  plot.ddd.eye_ah = br_anim3_new(&br->uiw.anims, BR_VEC3(0, 0, 0), BR_VEC3(0, 0, 100));
  br_anim_slerp(&br->uiw.anims, plot.ddd.eye_ah, true);
  plot.ddd.target_ah = br_anim3_new(&br->uiw.anims, BR_VEC3(0, 0, 0), BR_VEC3(0, 0, 0));
  br_anim_slerp_origin(&br->uiw.anims, plot.ddd.eye_ah, plot.ddd.target_ah);
  br_plot_create_texture(&plot, ex);
  plot.resizable_handle = brui_resizable_new(&br->uiw.resizables, ex, 0);
  plot.menu_resizable_handle = brui_resizable_new(&br->uiw.resizables, BR_EXTENT(0, 0, 300, ex.height), plot.resizable_handle);
  brui_resizable_show(plot.menu_resizable_handle, false);
  plot.legend_resizable_handle = brui_resizable_new2(&br->uiw.resizables, BR_EXTENT(ex.width - 110, 10, 100, 60), plot.resizable_handle, (brui_resizable_t) { 0 });
  br_da_push_t(int, (br->plots), plot);
  return br->plots.len - 1;
}

void br_plotter_remove_plot(br_plotter_t* br, int plot_index) {
  // TODO: Implement free list with plots...
  br_plot_deinit(&br_da_get(br->plots, plot_index));
  // 0 1 2 3 | 4
  //   |
  // 0 2 3   | 3
  int count_to_move = (br->plots.len - plot_index - 1);
  if (count_to_move > 0) {
    size_t bytes_to_move = sizeof(br->plots.arr[0]) * (size_t)count_to_move;
    memmove(&br_da_get(br->plots, plot_index), &br_da_get(br->plots, plot_index + 1), bytes_to_move);
  }
  --br->plots.len;
}

void br_plotter_data_remove(br_plotter_t* br, int group_id) {
  br_datas_t* pg = &br->groups;
  br_plots_t plots = br->plots;
  br_data_remove(pg, group_id);
  br_plots_remove_group(plots, group_id);
  br_da_remove_feeld(br->dagens, group_id, group_id);
}

void br_plotter_frame_end(br_plotter_t* br) {
  brfl_foreach(i, br->groups) {
    if (br->groups.arr[i].is_new == false) continue;
    bool any_added = false;
    for (int j = 0; j < br->plots.len; ++j) {
      if (br->plots.arr[j].kind == br_plot_kind_2d && br->groups.arr[i].kind == br_data_kind_2d) {
        br_da_push_t(int, br->plots.arr[j].data_info, br_plot_data(br->groups.arr[i].group_id));
        any_added = true;
      } else if (br->plots.arr[j].kind == br_plot_kind_3d) {
        br_da_push_t(int, br->plots.arr[j].data_info, br_plot_data(br->groups.arr[i].group_id));
        any_added = true;
      }
    }
    if (false == any_added) {
      switch (br->groups.arr[i].kind) {
        case br_data_kind_2d: {
          int id = br_plotter_add_plot_2d(br);
          br_da_push_t(int, br->plots.arr[id].data_info, br_plot_data(br->groups.arr[i].group_id));
        } break;
        case br_data_kind_3d: {
          int id = br_plotter_add_plot_3d(br);
          br_da_push_t(int, br->plots.arr[id].data_info, br_plot_data(br->groups.arr[i].group_id));
        } break;
        default: BR_UNREACHABLE("Kind: %d", br->groups.arr[i].kind);
      }
    }
    br->groups.arr[i].is_new = false;
  }
}

void br_plotter_export(br_plotter_t const* br, char const * path) {
  FILE* file = fopen(path, "w");
  if (file == NULL) {
    fprintf(stderr, "Failed to open path: `%s`", path);
    return;
  }
// TODO
#if 0
  fprintf(file, "--zoomx %f\n", br->uvZoom.x);
  fprintf(file, "--zoomy %f\n", br->uvZoom.y);
  fprintf(file, "--offsetx %f\n", br->uvOffset.x);
  fprintf(file, "--offsety %f\n", br->uvOffset.y);
#endif
  br_datas_export(br->groups, file);
  fclose(file);
}

void br_plotter_export_csv(br_plotter_t const* br, char const* path) {
  FILE* file = fopen(path, "w");
  // TODO: Show user an error message
  if (file == NULL) return;
  br_datas_export_csv(br->groups, file);
  fclose(file);
}

void br_plotter_datas_deinit(br_plotter_t* br) {
  br_datas_deinit(&br->groups);
  for (int i = 0; i < br->plots.len; ++i) {
    br->plots.arr[i].data_info.len = 0;
  }
  br_dagens_free(&br->dagens);
}

void br_plotter_datas_deinit_in_plot(br_plotter_t* br, int plot_id) {
  br_plot_t* plot = &br_da_get(br->plots, plot_id);
  for (int i = 0; i < plot->data_info.len; ++i) {
    br_plot_data_t pd = br_da_get(plot->data_info, i);
    br_anim_delete(&br->uiw.anims, pd.thickness_multiplyer_ah);
    br_data_remove(&br->groups, pd.group_id);
    for (int j = 0; j < br->plots.len; ++j) {
      if (plot_id == j) continue;
      br_plot_t* plot2 = &br_da_get(br->plots, j);
      br_da_remove_feeld(plot2->data_info, group_id, pd.group_id);
    }
  }
  plot->data_info.len = 0;
}
void br_plotter_datas_empty_in_plot(br_plotter_t* br, int plot_id) {
  br_plot_t* plot = &br_da_get(br->plots, plot_id);
  for (int i = 0; i < plot->data_info.len; ++i) {
    br_plot_data_t pd = br_da_get(plot->data_info, i);
    br_data_empty(br_data_get1(br->groups, pd.group_id));
  }
}

void br_on_fatal_error(void) {
  br_str_t config_file = { 0 };
  br_str_t config_file_old = { 0 };
  br_fs_get_config_dir(&config_file);
  br_fs_cd(&config_file, BR_STRL("plotter.br"));
  br_str_copy2(&config_file_old, config_file);
  br_str_push_strv(&config_file_old, BR_STRL(".old."));
  br_str_push_float(&config_file_old, (float)brpl_time());
  br_str_push_zero(&config_file);
  br_str_push_zero(&config_file_old);

  br_fs_move(config_file.str, config_file_old.str);

  br_str_free(config_file);
  br_str_free(config_file_old);
}
