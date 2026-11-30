#pragma once
#include "include/brui.h"
#include "src/br_data.h"
#include "src/br_math.h"

#include <stddef.h>

typedef enum br_drawable_kind_t {
  br_drawable_free = 0,
  br_drawable_data,
  br_drawable_grid,
  br_drawable_grid_numbers,
} br_drawable_kind_t;

typedef struct br_drawable_t {
  br_drawable_kind_t kind;
  int next_i;
  int previous_i;
  int plot_i;
  int camera_i;

  int thickness_ah;
  int highlight_thickness_ah;

  int visible_ah;

  int group_id; // Only for line

  br_vec2_t direction;

  bool ui_camera_select;
  bool ui_data_select;
} br_drawable_t;

typedef struct br_drawables_t {
  br_drawable_t* arr;
  int* free_arr;

  int len, cap;
  int free_len, free_next;
} br_drawables_t;

typedef struct br_plot_t {
  int resizable_handle;
  int menu_resizable_handle;
  int legend_resizable_handle;

  unsigned int texture_id;

  int selected_data_old;
  int selected_data;

  int first_drawable_i;
  int last_drawable_i;
  int active_drawable_i;

  bool follow;
  bool is_deleted;

  brui_collapse_t ui_add_new;
  brui_grid_t ui_add_new_grid;
} br_plot_t;

typedef struct br_plots_t {
  br_plot_t* arr;
  int len, cap;
} br_plots_t;

typedef struct br_anims_t br_anims_t;
void br_plot_construct(br_plots_t* plots, br_anims_t* anims, br_drawables_t* drawables);

void br_plot_remove_group(br_plot_t* plot, int group_id);
void br_plots_remove_group(br_plots_t plots, int group);

void br_plots_focus_visible(br_plots_t plot, br_datas_t groups);
void br_plot_focus_visible(br_plot_t* plot, br_datas_t groups, br_extent_t ex);

void br_plot_deinit(br_plot_t* plot);
void br_plot_create_texture(br_plot_t* br, br_extent_t ex);

int  br_plot_add_drawable(int plot_i, br_drawable_t drawable);
void br_plot_remove_drawable(int plot_i, int drawable_i);
