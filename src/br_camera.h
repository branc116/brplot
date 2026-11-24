#if !defined(BR_SRC_CAMERA_H)
#define BR_SRC_CAMERA_H 1
#include "src/br_math.h"

typedef struct br_cam2d_t {
  int zoom_ah, offset_ah;
  bool show_closest, show_x_closest, show_y_closest;
} br_cam2d_t;

typedef struct br_cam3d_t {
  int eye_ah, target_ah;
  br_vec3_t up;
  float fov_y, near_plane, far_plane;
} br_cam3d_t;

typedef enum br_camera_kind_t {
  br_camera_free,
  br_camera_2d,
  br_camera_3d,
} br_camera_kind_t;

typedef struct br_camera_t {
  br_camera_kind_t kind;
  union {
    br_cam2d_t cam2d;
    br_cam3d_t cam3d;
  };
} br_camera_t;

typedef struct br_cameras_t {
  br_camera_t* arr;
  int* free_arr;

  int len, cap;
  int free_len, free_next;
} br_cameras_t;

typedef struct br_anims_t br_anims_t;
void br_camera_init(br_anims_t* anims);

void br_cam2d_move(br_cam2d_t cam, br_vec2_t delta, br_size_t view_size);
void br_cam2d_zoom(br_cam2d_t cam, br_vec2_t how_much, br_vec2_t zoom_towards, br_extent_t view_extent);

// From view space to world space.
br_vec2d_t   br_cam2d_unapply(br_cam2d_t cam, br_vec2_t vec, br_extent_t view_extent);
br_vec3d_t   br_cam3d_unapply(br_cam3d_t cam, br_vec2_t vec, br_extent_t view_extent);
br_extentd_t br_cam2d_unapply_extent(br_cam2d_t cam, br_extent_t view_extent);

// From world space to view space.
br_vec2_t br_cam2d_apply(br_cam2d_t cam, br_vec2d_t vec, br_extent_t view_extent);
br_vec2_t br_cam3d_apply(br_cam3d_t cam, br_vec3_t vec, br_extent_t view_extent);

#endif

