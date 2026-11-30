#pragma once
#include "src/br_pp.h"
#include "src/br_anim.h"
#include "src/br_data.h"
#include "src/br_data_generator.h"
#include "src/br_gui.h"
#include "src/br_math.h"
#include "src/br_permastate.h"
#include "include/brplat.h"
#include "src/br_plot.h"
#include "src/br_theme.h"
#include "src/br_ui.h"
#include "src/br_series.h"
#include "src/br_camera.h"


#if BR_HAS_HOTRELOAD
typedef struct br_plotter_t br_plotter_t;
typedef struct br_hotreload_state_t {
  void (*func_loop)(struct br_plotter_t* gv);
  void (*func_loop_ui)(struct br_plotter_t* gv);
  void (*func_init)(struct br_plotter_t* gv);
  bool is_init_called;
  bool has_changed;
  void* handl;
  br_plotter_t* plotter;
} br_hotreload_state_t;
#endif

typedef void (*brp_callback_t)(br_plotter_t* plotter, void* user_data);
typedef struct br_plotter_callback_t {
  brp_callback_t function;
  void* user_data;
} br_plotter_callback_t;

typedef enum br_plotter_entity_kind_t {
  br_plotter_entity_none,
  br_plotter_entity_plot,
  br_plotter_entity_ui,
  br_plotter_entity_text_input,
} br_plotter_entity_kind_t;


typedef struct br_plotter_ui_t {
  brsp_id_t csv_file_opened;
  brsp_id_t font_path_id;
  brsp_id_t project_path_id;
  brgui_file_manager_t fm_state;
  brgui_csv_reader_t csv_state;
  brgui_add_expression_t add_expression;
  brgui_show_data_t show_data;

  int menu_extent_handle;
  float min_sampling;
  float cull_min;
  float default_grid_line_thickenss;
  struct {
    bool show;
  } help;
  struct {
    int selected_frame;
    int selected_nid;
    bool show;
  } memory;
  union {
#define BR_ALL_COLLAPSABLES 12
    struct {
      brui_collapse_t expand_file;
      brui_collapse_t expand_plots;
      brui_collapse_t expand_optimizations;
      brui_collapse_t expand_ui_styles;
      brui_collapse_t expand_ui_styles_shadows;
      brui_collapse_t expand_export;
      brui_collapse_t expand_data;
      brui_collapse_t expand_about;

      brui_collapse_t key_bindings;
      brui_collapse_t cli_help;
      brui_collapse_t c_help;
      brui_collapse_t python_help;
    };
    brui_collapse_t all_collapsables[BR_ALL_COLLAPSABLES];
  };
  bool debug;
  bool dark_theme;
  bool multisampling;
  bool show_license;
  bool show_about;
  bool show_log;
  bool show_atlas;
} br_plotter_ui_t;

typedef struct q_commands q_commands;
typedef struct br_plotter_t {
  br_datas_t groups;
  br_plots_t plots;
  br_dagens_t dagens;
  br_csv_parser_t csv_parser;
  br_serieses_t serieses;
  struct {
    br_plotter_callback_t* arr;
    size_t len, cap;
  } callbacks;
  br_cameras_t cameras;
  br_drawables_t drawables;

  // Any thread can write to this q, only render thread can pop
  q_commands* commands;

  brui_window_t uiw;

  struct {
    br_plotter_entity_kind_t active;
    union {
      int plot_id;
      int resizable_id;
      brsp_id_t input;
    };
  } action, hovered;

#if BR_HAS_HOTRELOAD
  br_hotreload_state_t hot_state;
#endif

  br_plotter_ui_t ui;

  bool exited;
} br_plotter_t;

br_plotter_t* br_plotter_malloc(void);
void        br_plotter_init(br_plotter_t* br);
void        br_plotter_deinit(br_plotter_t* br);
void        br_plotter_free(br_plotter_t* plotter);

void        br_plotter_one_iter(br_plotter_t* br);
void        br_plotter_update(br_plotter_t* br);

void        br_plotter_resize(br_plotter_t* br, float width, float height);
br_datas_t* br_plotter_get_br_datas(br_plotter_t* br);
void        br_plotter_switch_2d(br_plotter_t* br);
void        br_plotter_switch_3d(br_plotter_t* br);
void        br_plots_update_variables(br_plotter_t* br, br_plot_t* plot, br_datas_t const groups, br_vec2_t mouse_pos);
int         br_plotter_add_plot(br_plotter_t* br, br_camera_kind_t camera_kind);
void        br_plotter_remove_plot(br_plotter_t* br, int plot_index);
void        br_plotter_data_remove(br_plotter_t* br, int group_id);
void        br_plotter_export(br_plotter_t const* br, char const* path);
void        br_plotter_export_csv(br_plotter_t const* br, char const* path);
void        br_plotter_draw(br_plotter_t* br);
void        br_plotter_minimal(br_plotter_t* br);
void        br_plotter_frame_end(br_plotter_t* br);
void        br_plotter_datas_deinit(br_plotter_t* br);
void        br_plotter_datas_deinit_in_plot(br_plotter_t* br, int plot_id);
void        br_plotter_datas_empty_in_plot(br_plotter_t* br, int plot_id);

void        br_plotter_grid_draw(br_plotter_t* plotter, int drawable_i, br_u32 texture_id);
void        br_plotter_plot_draw(br_plotter_t* plotter, int plot_i);

int         br_plot_active_camera_index(br_plotter_t* br, int plot_i);
br_camera_t br_plot_active_camera(br_plotter_t* br, int plot_i);

br_drawable_t br_drawable_init(br_plotter_t* br, int plot_i, br_drawable_kind_t kind);

int         br_plotter_add_camera(br_plotter_t* br, br_camera_kind_t camera_kind);

void brgui_draw_grid_numbers(br_plotter_t* plotter, int texture_id, br_drawable_t drawable);

// Platform specific
void br_plotter_init_specifics_platform(br_plotter_t* br, int width, int height);
void br_plotter_deinit_specifics_platform(br_plotter_t* br);
void br_plotter_begin_drawing(br_plotter_t* br);
void br_plotter_end_drawing(br_plotter_t* br);

#if BR_HAS_HOTRELOAD
void br_hotreload_start(br_hotreload_state_t* s);
void br_hotreload_tick(br_hotreload_state_t* s);
void br_hotreload_tick_ui(br_hotreload_state_t* s);
#endif

void br_read_input_start(br_plotter_t* br);
void br_read_input_stop(void);

