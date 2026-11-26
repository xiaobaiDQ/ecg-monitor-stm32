# -*- coding: utf-8 -*-
"""
便携式单导联心电监测装置 (ecg-monitor-stm32) — 方案 A 外壳
掌上圆角两件式 M3 螺丝壳：底壳 + 上盖（内插止口），正面 3 键 / OLED / 蜂鸣器 / LED，
顶面 3.5mm 导联孔、右侧 microSD、底面 USB-C + 充电指示灯 + 电源开关。

用法（无头离线，推荐）：
    "E:\\Soft_ware\\Blender\\blender.exe" -b --factory-startup \
        --python scripts/blender/ecg_enclosure_a.py

产物：
    assets/3d/ecg_enclosure.blend
    assets/3d/stl/{top_shell,bottom_shell,key_caps}.stl
    assets/3d/renders/{01_front,02_iso_closed,03_openings,04_exploded}.png

约定：1 Blender 单位 = 1 mm（STL 导出 scale=1，切片软件按 mm 读取）。
改尺寸只需改下面「参数区」，整壳、开孔与内部占位会全部联动重生成。
"""

import bpy
import bmesh
import math
import os
from mathutils import Vector, Matrix

# ============================================================
# 参数区（按实物实测改这里，一键重生成）
# ============================================================
# ---- 外形 ----
OUT_W = 96.0            # 外形长 (X)
OUT_D = 64.0            # 外形宽 (Y)
OUT_H = 28.0            # 外形总高 (Z)
CORNER_R = 8.0          # 外形圆角半径
SEAM_Z = 16.0           # 上下壳分模面高度
BEVEL_R = 0.6           # 外棱倒圆（打印手感）

# ---- 壁厚 / 止口 ----
WALL_BOT = 2.8          # 底壳壁厚
WALL_TOP = 2.2          # 上盖壁厚
FLOOR_T = 2.2           # 底壳底板厚
ROOF_T = 2.2            # 上盖顶板厚
RIM_T = 2.3             # 底壳上沿（止口处）壁厚：内腔加宽以容纳上盖裙边
SKIRT_T = 1.2           # 上盖内插裙边厚度
SKIRT_GAP = 0.3         # 裙边单边配合间隙
SKIRT_BOTTOM = 13.2     # 裙边下端高度（底壳 z=13 起内腔加宽）

# ---- M3 螺丝柱（4 角，圆心=外形圆角圆心）----
POST_INSET = CORNER_R  # 螺丝柱中心到两外边距离
POST_R = 5.3           # 螺丝柱半径（与角部墙体熔合）
POST_TOP = 25.6        # 螺丝柱顶面（贴住上盖顶板内侧，留 0.2）
PILOT_D = 2.5          # M3 自攻底孔
PILOT_DEPTH = 9.0
M3_CLEAR_D = 3.4       # 上盖过孔
M3_CSK_D = 6.4         # 沉头锥大径
M3_CSK_DEPTH = 1.5

# ---- 内部层 / 承托 ----
BATTERY_W, BATTERY_D, BATTERY_H = 50.0, 34.0, 6.2   # 603450 1000mAh 软包 + 余量
BATTERY_Z = 2.4
BATTERY_GAP = 1.0       # 电池限位槽单边余量
BATTERY_FRAME_H = 1.6
STANDOFF_R = 2.75       # 中层承托板立柱半径
STANDOFF_XY = 30.0, 14.0
CARRIER_Z = 19.4        # 承托板底面
CARRIER_T = 1.2
CARRIER_W, CARRIER_D = 84.0, 54.0
CARRIER_NOTCH = 11.0    # 角部避让螺丝柱的缺口

# ---- 正面（上盖）----
OLED_MOD_W, OLED_MOD_D = 27.0, 28.0
OLED_WIN_W, OLED_WIN_D = 24.0, 13.0     # 可视窗
OLED_CX, OLED_CY = -17.0, 11.0
OLED_BEZEL = 1.3          # 内陷防漏光台阶宽
OLED_RECESS = 0.5         # 外面装饰凹陷深
OLED_Z = 24.2             # OLED 模块底面

LED_HOLE_D = 3.2
LED_XY = 41.0, 10.5
BUZZER_D, BUZZER_H = 12.0, 5.0
BUZZER_XY = 29.0, 16.0
BUZZER_HOLE_D = 1.3

KEY_R = 4.05             # 按键过孔半径（Ø8.1）
KEY_YS = -19.0
KEY_XS = (-26.0, 0.0, 26.0)
KEY_FLANGE_R = 4.5
KEY_STEM_R = 3.8
KEY_FLANGE_Z = 24.6
KEY_TOP_Z = 29.2

# ---- 四周开孔 ----
JACK_XY = 17.0, 23.0     # 顶面 3.5mm 导联孔 (y, z)，x=+OUT_W/2
JACK_HOLE_D = 6.4
SD_SLOT_X0, SD_SLOT_X1 = 20.0, 33.0
SD_SLOT_Z0, SD_SLOT_Z1 = 18.2, 20.2
USBC_W, USBC_H = 9.2, 3.6
USBC_Y, USBC_Z = -4.0, 5.6
PWR_LED_D = 2.2
PWR_LED_YZ = ((2.0, 11.0), (6.5, 11.0))
SW_SLOT_W, SW_SLOT_H = 6.5, 2.6
SW_SLOT_Y, SW_SLOT_Z = -15.0, 11.8

# ---- 内部模块占位（示意，按常见现成模块）----
MCU_W, MCU_D, MCU_T = 53.0, 23.0, 1.6      # STM32F103C8T6 最小系统板
MCU_XY = -15.0, 9.0
ADS_W, ADS_D, ADS_T = 20.0, 12.0, 2.6
ADS_XY = -20.0, -9.5
BLE_W, BLE_D, BLE_T = 27.0, 13.0, 3.5      # HC-08，天线朝 +X
BLE_XY = 28.0, -8.0
TP_W, TP_D, TP_T = 23.0, 19.0, 1.6         # TP4056 竖装模块 (y/z 平面)
TP_Y0, TP_Z0 = -9.0, 2.4
SD_BOARD_Y = 26.3
SWITCH_W, SWITCH_D, SWITCH_H = 6.0, 6.0, 4.0

# ---- 输出 ----
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BLEND_PATH = os.path.join(ROOT, "assets", "3d", "ecg_enclosure.blend")
STL_DIR = os.path.join(ROOT, "assets", "3d", "stl")
RENDER_DIR = os.path.join(ROOT, "assets", "3d", "renders")

GROUPS = {}   # 爆炸图分组 -> 对象列表
MODULES = []  # (名称, 对象列表)


# ============================================================
# 基础工具
# ============================================================
def scene_reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.unit_settings.system = "METRIC"
    sc.unit_settings.scale_length = 0.001
    sc.unit_settings.length_unit = "MILLIMETERS"


def link(ob):
    bpy.context.scene.collection.objects.link(ob)


def new_obj(name, me, mat=None):
    ob = bpy.data.objects.new(name, me)
    link(ob)
    if mat:
        me.materials.append(mat)
    return ob


def rr_pts(w, d, r, seg=18, cx=0.0, cy=0.0):
    """圆角矩形轮廓点（逆时针）。"""
    hw, hd = w / 2.0, d / 2.0
    r = max(0.0, min(r, hw - 0.01, hd - 0.01))
    pts = []
    corners = ((hw - r, hd - r, 0.0), (-hw + r, hd - r, 90.0),
               (-hw + r, -hd + r, 180.0), (hw - r, -hd + r, 270.0))
    for ox, oy, a0 in corners:
        for i in range(seg + 1):
            a = math.radians(a0 + 90.0 * i / seg)
            pts.append((cx + ox + r * math.cos(a), cy + oy + r * math.sin(a)))
    return pts


def prism_me(name, pts, z0, z1):
    bm = bmesh.new()
    vs = [bm.verts.new((x, y, z0)) for x, y in pts]
    f = bm.faces.new(vs)
    ret = bmesh.ops.extrude_face_region(bm, geom=[f])
    nv = [g for g in ret["geom"] if isinstance(g, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0.0, 0.0, z1 - z0), verts=nv)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return me


def box_me(name, center, size, rot_z=0.0):
    bm = bmesh.new()
    m = (Matrix.Translation(Vector(center)) @
         Matrix.Rotation(rot_z, 4, "Z") @
         Matrix.Diagonal(Vector(size).to_4d()))
    bmesh.ops.create_cube(bm, size=1.0, matrix=m)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return me


def lathe_me(name, profile, seg=64):
    """绕 Z 轴旋转 profile[(r,z)...]；首尾 r=0 时自动收成极点。"""
    bm = bmesh.new()
    rings = []
    for r, z in profile:
        if r < 1e-6:
            rings.append([bm.verts.new((0.0, 0.0, z))])
        else:
            rings.append([bm.verts.new((r * math.cos(2 * math.pi * i / seg),
                                        r * math.sin(2 * math.pi * i / seg), z))
                          for i in range(seg)])
    for A, B in zip(rings, rings[1:]):
        if len(A) == 1 and len(B) == 1:
            continue
        if len(A) == 1:
            for i in range(seg):
                bm.faces.new((A[0], B[i], B[(i + 1) % seg]))
        elif len(B) == 1:
            for i in range(seg):
                bm.faces.new((A[i], A[(i + 1) % seg], B[0]))
        else:
            for i in range(seg):
                bm.faces.new((A[i], A[(i + 1) % seg], B[(i + 1) % seg], B[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return me


def apply_mod(ob, mod):
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.modifier_apply(modifier=mod.name)


def bevel_obj(ob, width, segments=3, angle=40.0):
    if width <= 0:
        return
    m = ob.modifiers.new("bev", "BEVEL")
    m.width = width
    m.segments = segments
    m.limit_method = "ANGLE"
    m.angle_limit = math.radians(angle)
    m.use_clamp_overlap = True
    m.harden_normals = False
    apply_mod(ob, m)


def boolean(target, cutter, op="DIFFERENCE", solver="MANIFOLD"):
    m = target.modifiers.new("bool", "BOOLEAN")
    m.operation = op
    m.object = cutter
    m.solver = solver
    apply_mod(target, m)
    bpy.data.objects.remove(cutter, do_unlink=True)


def cutter_box(name, center, size, rot_z=0.0):
    return new_obj(name, box_me(name, center, size, rot_z))


def cutter_cyl(name, cx, cy, r, z0, z1, seg=48):
    me = lathe_me(name, [(0, z0), (r, z0), (r, z1), (0, z1)], seg)
    for v in me.vertices:
        v.co.x += cx
        v.co.y += cy
    return new_obj(name, me)


def cutter_cyl_x(name, cx, cy, cz, r, length, seg=48):
    """沿 X 轴的圆柱（端面开孔），length 为总长。"""
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=length)
    m = Matrix.Translation(Vector((cx, cy, cz))) @ Matrix.Rotation(math.radians(90), 4, "Y")
    bmesh.ops.transform(bm, matrix=m, verts=bm.verts)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return new_obj(name, me)


def cutter_cone_x(name, cx, cy, cz, r0, r1, depth, sign=1.0, seg=48):
    """沿 X 的锥体（端面倒角），sign=+1 时大径朝 +X。"""
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r0, radius2=r1, depth=depth)
    m = (Matrix.Translation(Vector((cx, cy, cz))) @
         Matrix.Rotation(math.radians(90) * sign, 4, "Y"))
    bmesh.ops.transform(bm, matrix=m, verts=bm.verts)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return new_obj(name, me)


def multi_cyl_cutter(name, xy_r_z, seg=32):
    """一个 cutter 内放多个 Z 轴圆柱：[(x,y,r,z0,z1), ...]"""
    bm = bmesh.new()
    for x, y, r, z0, z1 in xy_r_z:
        bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r,
                              depth=z1 - z0,
                              matrix=Matrix.Translation(Vector((x, y, (z0 + z1) / 2))))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return new_obj(name, me)


# ============================================================
# 材质
# ============================================================
MAT = {}


def mat(name, color, rough=0.5, metal=0.0, emis=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1.0)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if emis:
        b.inputs["Emission Color"].default_value = (*color, 1.0)
        b.inputs["Emission Strength"].default_value = emis
    m.diffuse_color = (*color, 1.0)
    return m


def build_materials():
    MAT["shell"] = mat("Shell_PC_ABS", (0.80, 0.79, 0.75), 0.44)
    MAT["cap"] = mat("Keycap_TPU", (0.09, 0.28, 0.34), 0.55)
    MAT["pcb"] = mat("PCB_FR4", (0.035, 0.16, 0.09), 0.62)
    MAT["pcb_blue"] = mat("PCB_Blue", (0.03, 0.10, 0.26), 0.60)
    MAT["dark"] = mat("Plastic_Black", (0.045, 0.048, 0.052), 0.58)
    MAT["chip"] = mat("IC_Epoxy", (0.02, 0.02, 0.022), 0.42)
    MAT["metal"] = mat("Stainless", (0.62, 0.63, 0.66), 0.28, 1.0)
    MAT["battery"] = mat("LiPo_Pouch", (0.30, 0.31, 0.35), 0.78)
    MAT["glass"] = mat("OLED_Glass", (0.012, 0.014, 0.018), 0.08)
    MAT["card"] = mat("microSD", (0.11, 0.11, 0.14), 0.50)
    MAT["label"] = mat("Label_Dark", (0.04, 0.04, 0.045), 0.85)
    MAT["lens"] = mat("LED_Lens", (0.20, 0.80, 0.52), 0.18, 0.0, 1.2)
    MAT["lens_amber"] = mat("LED_Amber", (0.95, 0.55, 0.12), 0.18, 0.0, 1.0)
    MAT["label_bg"] = mat("Label_BG", (0.97, 0.97, 0.96), 0.9, 0.0, 0.35)


# ============================================================
# 外壳
# ============================================================
def build_bottom_shell():
    name = "ECG_BOTTOM_SHELL"
    ob = new_obj(name, prism_me(name, rr_pts(OUT_W, OUT_D, CORNER_R), 0.0, SEAM_Z), MAT["shell"])
    bevel_obj(ob, BEVEL_R, 3)

    # 内腔：z 2.2..13 壁厚 2.8；13..16 止口处加宽到 2.3
    cav = new_obj("cav1", prism_me("cav1", rr_pts(OUT_W - 2 * WALL_BOT, OUT_D - 2 * WALL_BOT,
                                                  CORNER_R - WALL_BOT), FLOOR_T, 13.0))
    boolean(ob, cav)
    cav = new_obj("cav2", prism_me("cav2", rr_pts(OUT_W - 2 * RIM_T, OUT_D - 2 * RIM_T,
                                                  CORNER_R - RIM_T), 13.0, SEAM_Z + 1.0))
    boolean(ob, cav)

    # 4 个 M3 角柱
    px, py = OUT_W / 2 - POST_INSET, OUT_D / 2 - POST_INSET
    for sx in (-1, 1):
        for sy in (-1, 1):
            post = new_obj("post", lathe_me("post", [(0, FLOOR_T - 0.4), (POST_R, FLOOR_T - 0.4),
                                                     (POST_R, POST_TOP), (0, POST_TOP)], 64))
            post.location = (sx * px, sy * py, 0.0)
            boolean(ob, post, "UNION")

    # 中层承托板立柱 (M2.5)
    for sx in (-1, 1):
        for sy in (-1, 1):
            st = new_obj("standoff", lathe_me("standoff",
                                              [(0, FLOOR_T - 0.4), (STANDOFF_R, FLOOR_T - 0.4),
                                               (STANDOFF_R, CARRIER_Z), (0, CARRIER_Z)], 40))
            st.location = (sx * STANDOFF_XY[0], sy * STANDOFF_XY[1], 0.0)
            boolean(ob, st, "UNION")

    # 电池限位框（4 根矮筋，留 1mm 单边余量）
    bx, by = BATTERY_W / 2 + BATTERY_GAP, BATTERY_D / 2 + BATTERY_GAP
    fz0, fz1 = FLOOR_T - 0.1, FLOOR_T + BATTERY_FRAME_H
    ribs = [((0, by + 1.0), (BATTERY_W + 2 * BATTERY_GAP + 4.0, 2.0)),
            ((0, -by - 1.0), (BATTERY_W + 2 * BATTERY_GAP + 4.0, 2.0)),
            ((bx + 1.0, 0), (2.0, BATTERY_D + 2 * BATTERY_GAP)),
            ((-bx - 1.0, 0), (2.0, BATTERY_D + 2 * BATTERY_GAP))]
    for (cxy, (sw, sd)) in ribs:
        r = new_obj("rib", box_me("rib", (cxy[0], cxy[1], (fz0 + fz1) / 2), (sw, sd, fz1 - fz0)))
        boolean(ob, r, "UNION")

    # ---- 底面（x = -OUT_W/2 端面）开孔 ----
    cut = cutter_box("usbc", (-OUT_W / 2 + 1.45, USBC_Y, USBC_Z), (3.2, USBC_W, USBC_H))
    boolean(ob, cut)
    cut = cutter_box("usbc_ch", (-OUT_W / 2 + 0.25, USBC_Y, USBC_Z),
                     (0.5, USBC_W + 0.8, USBC_H + 0.8))
    boolean(ob, cut)
    for (ly, lz) in PWR_LED_YZ:
        boolean(ob, cutter_cyl_x("pled", -OUT_W / 2 + 1.4, ly, lz, PWR_LED_D / 2, 3.4))
    boolean(ob, cutter_box("sw", (-OUT_W / 2 + 1.4, SW_SLOT_Y, SW_SLOT_Z),
                           (3.2, SW_SLOT_W, SW_SLOT_H)))

    # 螺丝底孔 / 承托板立柱底孔
    for sx in (-1, 1):
        for sy in (-1, 1):
            boolean(ob, cutter_cyl("pilot", sx * px, sy * py, PILOT_D / 2,
                                   POST_TOP - PILOT_DEPTH, POST_TOP + 1.0))
            boolean(ob, cutter_cyl("pilot2", sx * STANDOFF_XY[0], sy * STANDOFF_XY[1], 1.05,
                                   CARRIER_Z - 5.0, CARRIER_Z + 1.0, 24))
    return ob


def build_top_shell():
    name = "ECG_TOP_SHELL"
    ob = new_obj(name, prism_me(name, rr_pts(OUT_W, OUT_D, CORNER_R), SEAM_Z, OUT_H), MAT["shell"])
    bevel_obj(ob, BEVEL_R, 3)

    # 内腔（顶板 25.8..28）
    cav = new_obj("cav", prism_me("cav", rr_pts(OUT_W - 2 * WALL_TOP, OUT_D - 2 * WALL_TOP,
                                                CORNER_R - WALL_TOP), SEAM_Z - 1.0, OUT_H - ROOF_T))
    boolean(ob, cav)

    # 内插裙边（止口）：inset 2.6..3.8，上端插入顶板 0.4 保证熔合
    so = RIM_T + SKIRT_GAP
    skirt = new_obj("skirt", prism_me("skirt", rr_pts(OUT_W - 2 * so, OUT_D - 2 * so, CORNER_R - so),
                                      SKIRT_BOTTOM, OUT_H - ROOF_T + 0.4))
    hole = new_obj("skirt_hole", prism_me("skirt_hole",
                                          rr_pts(OUT_W - 2 * (so + SKIRT_T), OUT_D - 2 * (so + SKIRT_T),
                                                 CORNER_R - so - SKIRT_T),
                                          SKIRT_BOTTOM - 1.0, OUT_H))
    boolean(skirt, hole)
    boolean(ob, skirt, "UNION")

    # 裙边避让：螺丝柱 / 导联孔 / SD 卡
    px, py = OUT_W / 2 - POST_INSET, OUT_D / 2 - POST_INSET
    for sx in (-1, 1):
        for sy in (-1, 1):
            boolean(ob, cutter_cyl("sk_cut", sx * px, sy * py, POST_R + 0.25,
                                   SEAM_Z - 4.0, OUT_H - ROOF_T - 0.05))
    # 注意：避让体只能删裙边（inset 2.6..3.8），不得穿透外壁
    boolean(ob, cutter_box("sk_jack", (OUT_W / 2 - 3.45, JACK_XY[0], 22.8), (2.3, 7.6, 7.6)))
    boolean(ob, cutter_box("sk_sd", ((SD_SLOT_X0 + SD_SLOT_X1) / 2, OUT_D / 2 - 3.25,
                                     (SD_SLOT_Z0 + SD_SLOT_Z1) / 2),
                           (SD_SLOT_X1 - SD_SLOT_X0 + 4.0, 1.7, 5.4)))

    # ---- 正面：OLED 视窗（外装饰凹台 + 内防漏光台阶 + 通窗）----
    boolean(ob, cutter_box("ol_win", (OLED_CX, OLED_CY, OUT_H - 2.0),
                           (OLED_WIN_W, OLED_WIN_D, 3.0)))
    boolean(ob, cutter_box("ol_rec", (OLED_CX, OLED_CY, OUT_H - OLED_RECESS / 2),
                           (OLED_WIN_W + 2 * OLED_BEZEL, OLED_WIN_D + 2 * OLED_BEZEL,
                            OLED_RECESS + 0.2)))
    boolean(ob, cutter_box("ol_pocket", (OLED_CX, OLED_CY, OUT_H - ROOF_T + 0.3),
                           (OLED_MOD_W - 1.0, 15.0, 0.62)))

    # ---- 正面：状态 LED 导光孔 ----
    boolean(ob, cutter_cyl("led", LED_XY[0], LED_XY[1], LED_HOLE_D / 2, OUT_H - 3.0, OUT_H + 0.5))
    boolean(ob, cutter_cyl("led_csk", LED_XY[0], LED_XY[1], 2.8, OUT_H - 0.55, OUT_H + 0.5))

    # ---- 正面：蜂鸣器出音孔阵 ----
    holes = [(BUZZER_XY[0], BUZZER_XY[1], BUZZER_HOLE_D / 2, OUT_H - ROOF_T - 0.5, OUT_H + 0.5)]
    for i in range(6):
        a = math.radians(60 * i)
        holes.append((BUZZER_XY[0] + 2.9 * math.cos(a), BUZZER_XY[1] + 2.9 * math.sin(a),
                      BUZZER_HOLE_D / 2, OUT_H - ROOF_T - 0.5, OUT_H + 0.5))
    for i in range(10):
        a = math.radians(36 * i + 18)
        holes.append((BUZZER_XY[0] + 5.0 * math.cos(a), BUZZER_XY[1] + 5.0 * math.sin(a),
                      BUZZER_HOLE_D / 2, OUT_H - ROOF_T - 0.5, OUT_H + 0.5))
    boolean(ob, multi_cyl_cutter("buzz", holes))

    # ---- 正面：3 个按键过孔 + 外倒角 ----
    for kx in KEY_XS:
        boolean(ob, cutter_cyl("key", kx, KEY_YS, KEY_R, OUT_H - 4.0, OUT_H + 0.5))
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=48, radius1=KEY_R + 0.02,
                              radius2=KEY_R + 0.7, depth=0.7,
                              matrix=Matrix.Translation(Vector((kx, KEY_YS, OUT_H - 0.35))))
        me = bpy.data.meshes.new("key_ch")
        bm.to_mesh(me)
        bm.free()
        boolean(ob, new_obj("key_ch", me))

    # ---- 顶面：3.5mm 导联线接口 ----
    boolean(ob, cutter_cyl_x("jack", OUT_W / 2 - 1.6, JACK_XY[0], JACK_XY[1], JACK_HOLE_D / 2, 3.6))
    boolean(ob, cutter_cone_x("jack_ch", OUT_W / 2 - 0.38, JACK_XY[0], JACK_XY[1],
                              JACK_HOLE_D / 2 + 0.02, JACK_HOLE_D / 2 + 0.8, 0.8, 1.0))

    # ---- 右侧面：microSD 卡槽 ----
    boolean(ob, cutter_box("sd", ((SD_SLOT_X0 + SD_SLOT_X1) / 2, OUT_D / 2 - 1.2,
                                  (SD_SLOT_Z0 + SD_SLOT_Z1) / 2),
                           (SD_SLOT_X1 - SD_SLOT_X0, 4.0, SD_SLOT_Z1 - SD_SLOT_Z0)))
    boolean(ob, cutter_box("sd_rec", ((SD_SLOT_X0 + SD_SLOT_X1) / 2, OUT_D / 2 - 0.3,
                                      (SD_SLOT_Z0 + SD_SLOT_Z1) / 2),
                           (SD_SLOT_X1 - SD_SLOT_X0 + 3.0, 0.9, SD_SLOT_Z1 - SD_SLOT_Z0 + 2.4)))

    # ---- M3 沉头过孔 ----
    for sx in (-1, 1):
        for sy in (-1, 1):
            boolean(ob, cutter_cyl("m3", sx * px, sy * py, M3_CLEAR_D / 2,
                                   OUT_H - ROOF_T - 1.0, OUT_H + 0.5))
            bm = bmesh.new()
            bmesh.ops.create_cone(bm, cap_ends=True, segments=64,
                                  radius1=M3_CLEAR_D / 2, radius2=M3_CSK_D / 2,
                                  depth=M3_CSK_DEPTH,
                                  matrix=Matrix.Translation(Vector((sx * px, sy * py,
                                                                   OUT_H - M3_CSK_DEPTH / 2))))
            me = bpy.data.meshes.new("csk")
            bm.to_mesh(me)
            bm.free()
            boolean(ob, new_obj("csk", me))
    return ob


def build_key_caps():
    prof = [(0.0, KEY_FLANGE_Z), (KEY_FLANGE_R, KEY_FLANGE_Z), (KEY_FLANGE_R, KEY_FLANGE_Z + 0.9),
            (KEY_STEM_R + 0.15, KEY_FLANGE_Z + 1.0), (KEY_STEM_R, KEY_FLANGE_Z + 1.5),
            (KEY_STEM_R, KEY_TOP_Z - 0.9), (KEY_STEM_R - 0.7, KEY_TOP_Z), (0.0, KEY_TOP_Z)]
    bm_all = bmesh.new()
    for _ in KEY_XS:
        me = lathe_me("cap", prof, 64)
        bm_all.from_mesh(me)
        bpy.data.meshes.remove(me)
    n = len(bm_all.verts) // 3
    for i, v in enumerate(bm_all.verts):
        v.co.x += KEY_XS[i // n]
        v.co.y += KEY_YS
    me = bpy.data.meshes.new("KEY_CAPS")
    bm_all.to_mesh(me)
    bm_all.free()
    return new_obj("ECG_KEY_CAPS", me, MAT["cap"])


# ============================================================
# 内部模块占位
# ============================================================
def add_module(name, objs, group):
    for o in objs:
        o["group"] = group
        GROUPS.setdefault(group, []).append(o)
    MODULES.append((name, objs))


def build_modules(carrier):
    # 电池
    b = new_obj("MOD_BATTERY", box_me("b", (0, 0, BATTERY_Z + BATTERY_H / 2),
                                      (BATTERY_W, BATTERY_D, BATTERY_H)), MAT["battery"])
    bevel_obj(b, 1.2, 3)
    add_module("LiPo", [b], "battery")

    # 承托板 + 4 角让位
    for sx in (-1, 1):
        for sy in (-1, 1):
            cut = cutter_box("notch", (sx * (CARRIER_W / 2 - CARRIER_NOTCH / 2 + 0.01),
                                       sy * (CARRIER_D / 2 - CARRIER_NOTCH / 2 + 0.01),
                                       CARRIER_Z + CARRIER_T / 2),
                             (CARRIER_NOTCH, CARRIER_NOTCH, CARRIER_T + 0.6))
            boolean(carrier, cut)
    add_module("Carrier", [carrier], "plate")

    z0 = CARRIER_Z + CARRIER_T            # 20.6

    # STM32F103C8T6 最小系统板 + QFP + SWD
    mcu = new_obj("MOD_MCU", box_me("mcu", (MCU_XY[0], MCU_XY[1], z0 + MCU_T / 2),
                                    (MCU_W, MCU_D, MCU_T)), MAT["pcb_blue"])
    chip = new_obj("MOD_MCU_IC", box_me("chip", (MCU_XY[0] + 4, MCU_XY[1] + 2, z0 + MCU_T + 0.55),
                                        (7.0, 7.0, 1.1)), MAT["chip"])
    hdr = new_obj("MOD_SWD", box_me("hdr", (MCU_XY[0] - 21.2, MCU_XY[1] + 2, z0 + MCU_T + 1.2),
                                    (10.2, 2.54, 2.4)), MAT["dark"])
    add_module("STM32", [mcu, chip, hdr], "plate")

    # ADS1292R
    ads = new_obj("MOD_ADS", box_me("ads", (ADS_XY[0], ADS_XY[1], z0 + ADS_T / 2),
                                    (ADS_W, ADS_D, ADS_T)), MAT["pcb"])
    ads_ic = new_obj("MOD_ADS_IC", box_me("ads_ic", (ADS_XY[0] - 4, ADS_XY[1], z0 + ADS_T + 0.4),
                                          (7.0, 7.0, 0.8)), MAT["chip"])
    add_module("ADS1292R", [ads, ads_ic], "plate")

    # HC-08（天线朝 +X）
    ble = new_obj("MOD_HC08", box_me("ble", (BLE_XY[0], BLE_XY[1], z0 + 0.5),
                                     (BLE_W, BLE_D, 1.0)), MAT["pcb"])
    can = new_obj("MOD_HC08_CAN", box_me("can", (BLE_XY[0] - 2.0, BLE_XY[1], z0 + 2.0),
                                         (17.0, 8.6, 2.2)), MAT["metal"])
    hdr2 = new_obj("MOD_HC08_HDR", box_me("hdr2", (BLE_XY[0] - 11.0, BLE_XY[1], z0 + 1.8),
                                          (5.0, 8.0, 1.6)), MAT["dark"])
    add_module("HC-08", [ble, can, hdr2], "plate")

    # HC-08 定位隔筋（立在承托板上，靠天线侧留净空）
    rib_a = new_obj("MOD_RIB_A", box_me("rib_a", (13.0, -7.0, z0 + 2.2), (1.2, 19.0, 4.4)),
                    MAT["shell"])
    rib_b = new_obj("MOD_RIB_B", box_me("rib_b", (28.0, 7.4, z0 + 2.2), (30.0, 1.2, 4.4)),
                    MAT["shell"])
    add_module("AntennaGuide", [rib_a, rib_b], "plate")

    # TP4056 竖装模块 + USB-C 座
    tpc = new_obj("MOD_TP4056", box_me("tp", (-44.0, TP_Y0 + TP_W / 2, TP_Z0 + TP_D / 2),
                                       (1.6, TP_W, TP_D)), MAT["pcb"])
    usb = new_obj("MOD_USBC", box_me("usb", (-46.3, USBC_Y, USBC_Z),
                                     (2.6, 8.8, 3.4)), MAT["dark"])
    add_module("TP4056", [tpc, usb], "plate")

    # 充电指示 LED（CHRG 红 / STDBY 绿）导光柱
    pleds = []
    for (ly, lz), key in zip(PWR_LED_YZ, ("lens_amber", "lens")):
        p = new_obj("MOD_PWR_LED", lathe_me("pled", [(0, 0), (0.9, 0), (0.9, 0.55), (0, 0.55)], 24),
                    MAT[key])
        p.rotation_euler = (0, math.radians(90), 0)
        p.location = (-OUT_W / 2 + 0.3, ly, lz)
        pleds.append(p)
    add_module("PWR LEDs", pleds, "plate")

    # microSD 竖装卡座 + 卡
    sxx = (SD_SLOT_X0 + SD_SLOT_X1) / 2
    sdbrd = new_obj("MOD_SD_BOARD", box_me("sdb", (sxx, SD_BOARD_Y + 0.8, 21.0),
                                           (15.0, 1.6, 9.0)), MAT["pcb"])
    sock = new_obj("MOD_SD_SOCKET", box_me("sock", (sxx, 24.6, 18.9), (13.0, 3.4, 3.0)),
                   MAT["dark"])
    card = new_obj("MOD_SD_CARD", box_me("card", (sxx, 29.0, 18.9), (11.0, 8.0, 0.9)),
                   MAT["card"])
    add_module("microSD", [sdbrd, sock, card], "face")

    # 蜂鸣器
    buz = new_obj("MOD_BUZZER", lathe_me("buz", [(0, OUT_H - ROOF_T - BUZZER_H),
                                                 (BUZZER_D / 2, OUT_H - ROOF_T - BUZZER_H),
                                                 (BUZZER_D / 2, OUT_H - ROOF_T - 0.2),
                                                 (0, OUT_H - ROOF_T - 0.2)], 48), MAT["dark"])
    buz.location = (BUZZER_XY[0], BUZZER_XY[1], 0.0)
    add_module("Buzzer", [buz], "face")

    # 状态 LED（顶部导光孔内的绿色导光柱）
    led = new_obj("MOD_LED", lathe_me("led", [(0, 21.4), (2.2, 21.4), (2.2, 27.45),
                                              (1.6, 27.6), (0, 27.6)], 32),
                  MAT["lens"])
    led.location = (LED_XY[0], LED_XY[1], 0.0)
    add_module("LED", [led], "face")

    # 3.5mm 导联插座（body 在墙内，barrel 穿孔）
    jack = new_obj("MOD_JACK", box_me("jack", (40.0, JACK_XY[0], 23.2), (8.0, 6.0, 4.6)),
                   MAT["dark"])
    barrel = new_obj("MOD_JACK_BARREL", lathe_me("bar", [(0, 0), (3.05, 0), (3.05, 4.4), (0, 4.4)],
                                                 40), MAT["metal"])
    barrel.rotation_euler = (0, math.radians(90), 0)
    barrel.location = (OUT_W / 2 - 4.4, JACK_XY[0], JACK_XY[1])
    add_module("3.5mm Jack", [jack, barrel], "face")

    # OLED 模块（贴在顶板内侧）
    oled = new_obj("MOD_OLED", box_me("oled", (OLED_CX, OLED_CY, OLED_Z + 0.7),
                                      (OLED_MOD_W, OLED_MOD_D, 1.4)), MAT["pcb"])
    glass = new_obj("MOD_OLED_GLASS", box_me("glass", (OLED_CX, OLED_CY, OLED_Z + 1.42),
                                             (OLED_WIN_W - 0.6, OLED_WIN_D - 0.6, 0.1)),
                    MAT["glass"])
    add_module("OLED", [oled, glass], "face")

    # 3 键轻触开关
    sw_objs = []
    for kx in KEY_XS:
        sw = new_obj("MOD_SW", box_me("sw", (kx, KEY_YS, z0 + 1.9),
                                      (SWITCH_W, SWITCH_D, 3.8)), MAT["dark"])
        pl = new_obj("MOD_SW_PL", lathe_me("pl", [(0, z0 + 3.8), (1.75, z0 + 3.8),
                                                  (1.75, z0 + 4.25), (0, z0 + 4.25)], 24),
                     MAT["dark"])
        pl.location = (kx, KEY_YS, 0.0)
        sw_objs += [sw, pl]
    add_module("Keys", sw_objs, "plate")

    # 电源拨动开关
    swb = new_obj("MOD_PWR_SW", box_me("psw", (-44.0, SW_SLOT_Y, 11.5), (3.0, 7.0, 4.6)),
                  MAT["dark"])
    knob = new_obj("MOD_PWR_KNOB", box_me("knob", (-45.6, SW_SLOT_Y + 1.0, SW_SLOT_Z),
                                          (2.2, 2.6, 1.9)), MAT["dark"])
    add_module("PowerSW", [swb, knob], "plate")

    # 4 颗 M3 沉头螺丝（带内六角槽，便于在渲染中辨识）
    sc_objs = []
    px, py = OUT_W / 2 - POST_INSET, OUT_D / 2 - POST_INSET
    for sx in (-1, 1):
        for sy in (-1, 1):
            prof = [(0.0, 18.0), (1.45, 18.0), (1.45, 26.45), (3.05, 27.96), (0.0, 27.96)]
            screw = new_obj("MOD_SCREW", lathe_me("screw", prof, 40), MAT["metal"])
            screw.location = (sx * px, sy * py, 0.0)
            # 内六角槽：六方柱切除，槽底留金属色
            bm = bmesh.new()
            bmesh.ops.create_cone(bm, cap_ends=True, segments=6, radius1=1.62, radius2=1.62,
                                  depth=1.5,
                                  matrix=Matrix.Translation(Vector((sx * px, sy * py, 27.75))))
            hm = bpy.data.meshes.new("hex")
            bm.to_mesh(hm)
            bm.free()
            bpy.context.view_layer.update()
            boolean(screw, new_obj("hex", hm))
            bpy.context.view_layer.update()
            sc_objs.append(screw)
    add_module("M3 Screws", sc_objs, "screw")


# ============================================================
# 自检
# ============================================================
def aabb(ob):
    vs = [ob.matrix_world @ Vector(c) for c in ob.bound_box]
    mn = Vector((min(v.x for v in vs), min(v.y for v in vs), min(v.z for v in vs)))
    mx = Vector((max(v.x for v in vs), max(v.y for v in vs), max(v.z for v in vs)))
    return mn, mx


def collision_report():
    bpy.context.view_layer.update()
    boxes = []
    for name, objs in MODULES:
        if name in ("M3 Screws", "Carrier", "AntennaGuide"):
            continue
        for o in objs:
            mn, mx = aabb(o)
            boxes.append((f"{name}/{o.name}", mn, mx))
    bad = []
    for i in range(len(boxes)):
        for j in range(i + 1, len(boxes)):
            n1, a1, b1 = boxes[i]
            n2, a2, b2 = boxes[j]
            if n1.split("/")[0] == n2.split("/")[0]:
                continue
            ov = min(b1.x, b2.x) - max(a1.x, a2.x)
            ovy = min(b1.y, b2.y) - max(a1.y, a2.y)
            ovz = min(b1.z, b2.z) - max(a1.z, a2.z)
            if ov > 0.05 and ovy > 0.05 and ovz > 0.05:
                bad.append(f"{n1} <-> {n2} ({ov:.2f},{ovy:.2f},{ovz:.2f})")
    print("\n[COLLISION CHECK] 模块间穿模：", "无" if not bad else len(bad))
    for s in bad:
        print("   !", s)
    return bad


def mesh_report(ob):
    bm = bmesh.new()
    bm.from_mesh(ob.data)
    non_manifold = sum(1 for e in bm.edges if not e.is_manifold)
    vol = bm.calc_volume(signed=True)
    bm.free()
    print(f"[MESH] {ob.name}: verts={len(ob.data.vertices)} faces={len(ob.data.polygons)} "
          f"non_manifold_edges={non_manifold} volume={vol / 1000.0:.1f} cm3")


def build_all():
    scene_reset()
    build_materials()

    bottom = build_bottom_shell()
    top = build_top_shell()
    caps = build_key_caps()
    for ob, g in ((bottom, "bottom"), (top, "cover"), (caps, "caps")):
        ob["group"] = g
        GROUPS.setdefault(g, []).append(ob)

    carrier = new_obj("MOD_CARRIER", box_me("carrier", (0, 0, CARRIER_Z + CARRIER_T / 2),
                                            (CARRIER_W, CARRIER_D, CARRIER_T)), MAT["pcb"])
    build_modules(carrier)

    for ob in (bottom, top, caps):
        mesh_report(ob)
    collision_report()
    return bottom, top, caps


# ============================================================
# 导出
# ============================================================
def export_stl(ob, path):
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.wm.stl_export(filepath=path, export_selected_objects=True,
                          apply_modifiers=True, global_scale=1.0,
                          use_scene_unit=False, ascii_format=False)
    print("[STL]", path, os.path.getsize(path) // 1024, "KB")


# ============================================================
# 渲染
# ============================================================
def setup_render():
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x = 1600
    sc.render.resolution_y = 1200
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGB"
    sc.render.film_transparent = False
    for attr, val in (("taa_render_samples", 160), ("use_shadows", True),
                      ("use_raytracing", True), ("use_gtao", True)):
        if hasattr(sc.eevee, attr):
            try:
                setattr(sc.eevee, attr, val)
            except Exception as e:
                print("[EEVEE] skip", attr, e)
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.look = "AgX - Medium High Contrast"
    sc.view_settings.exposure = 0.15

    w = bpy.data.worlds.new("W")
    sc.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.70, 0.73, 0.76, 1.0)
    bg.inputs[1].default_value = 0.45

    def sun(name, direction, energy, angle_deg):
        d = bpy.data.lights.new(name, "SUN")
        d.energy = energy
        d.angle = math.radians(angle_deg)
        o = bpy.data.objects.new(name, d)
        link(o)
        o.rotation_euler = (-Vector(direction)).to_track_quat("Z", "Y").to_euler()
        return o

    sun("Key", (-0.55, -0.75, 1.0), 4.2, 10)
    sun("Fill", (0.9, -0.35, 0.55), 1.5, 45)
    sun("Rim", (0.15, 0.95, 0.45), 2.0, 25)

    me = box_me("floor", (0, 0, -0.6), (4000, 4000, 1.2))
    return new_obj("FLOOR", me, mat("Floor", (0.70, 0.71, 0.72), 0.85))


def make_camera(name, loc, target, lens=55.0, ortho=None):
    cd = bpy.data.cameras.new(name)
    cd.lens = lens
    if ortho:
        cd.type = "ORTHO"
        cd.ortho_scale = ortho
    ob = bpy.data.objects.new(name, cd)
    link(ob)
    ob.location = loc
    d = Vector(target) - Vector(loc)
    ob.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
    return ob


def render_to(cam, path):
    sc = bpy.context.scene
    sc.camera = cam
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print("[RENDER]", path)


def label(text, pos, cam, size=5.2, align="CENTER"):
    """朝向相机的标签（带白底）。返回 (对象列表, 文字宽度, 锚点)。"""
    cu = bpy.data.curves.new("lbl_" + text, "FONT")
    cu.body = text
    cu.size = size
    cu.align_x = align
    cu.align_y = "CENTER"
    ob = bpy.data.objects.new("LBL_" + text, cu)
    link(ob)
    ob.location = pos
    ob.rotation_euler = cam.rotation_euler
    ob.data.materials.append(MAT["label"])
    bpy.context.view_layer.update()
    xs = [v[0] for v in ob.bound_box]
    ys = [v[1] for v in ob.bound_box]
    w = max(xs) - min(xs)
    h = max(ys) - min(ys)
    cx = (max(xs) + min(xs)) / 2
    me = box_me("lblbg", (0, 0, 0), (w + 3.0, h + 2.2, 0.5))
    bg = new_obj("LBLBG_" + text, me, MAT["label_bg"])
    bg.rotation_euler = cam.rotation_euler
    bg.location = Vector(pos) + cam.rotation_euler.to_matrix() @ Vector((cx, 0, -0.4))
    return [ob, bg], w, pos


def bbox_center(objs):
    bpy.context.view_layer.update()
    pts = []
    for ob in objs:
        pts += [ob.matrix_world @ Vector(c) for c in ob.bound_box]
    mn = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    mx = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    return (mn + mx) / 2


def fit_ortho(cam, objs, margin=1.03, side_pad=1.20):
    """正交相机自动取景：按投影包围盒设定 ortho_scale 并对中。"""
    bpy.context.view_layer.update()
    sc = bpy.context.scene
    aspect = sc.render.resolution_x / sc.render.resolution_y
    inv = cam.matrix_world.inverted()
    pts = []
    for ob in objs:
        pts += [inv @ (ob.matrix_world @ Vector(c)) for c in ob.bound_box]
    xs = [p.x for p in pts]
    ys = [p.y for p in pts]
    w = max(xs) - min(xs)
    h = max(ys) - min(ys)
    cam.data.ortho_scale = max(w, h * aspect) * margin * side_pad
    cx = (max(xs) + min(xs)) / 2
    cy = (max(ys) + min(ys)) / 2
    cam.location = cam.location + cam.matrix_world.to_3x3() @ Vector((cx, cy, 0))
    bpy.context.view_layer.update()


def tube(name, p0, p1, r=0.32, seg=10):
    d = Vector(p1) - Vector(p0)
    L = d.length
    if L < 0.01:
        return []
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=L,
                          matrix=Matrix.Translation((0, 0, L / 2)))
    q = Vector((0, 0, 1)).rotation_difference(d.normalized())
    bmesh.ops.transform(bm, matrix=Matrix.Translation(Vector(p0)) @ q.to_matrix().to_4x4(),
                        verts=bm.verts)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    return [new_obj(name, me, MAT["label"])]


def callouts(items, cam, all_parts, size=5.2):
    """引线标注：左右两列，列位跟随零件包围盒，并按标注反推画幅。"""
    sc = bpy.context.scene
    aspect = sc.render.resolution_x / sc.render.resolution_y
    bpy.context.view_layer.update()
    inv = cam.matrix_world.inverted()

    pts = []
    for ob in all_parts:
        pts += [inv @ (ob.matrix_world @ Vector(c)) for c in ob.bound_box]
    minx, maxx = min(p.x for p in pts), max(p.x for p in pts)
    miny, maxy = min(p.y for p in pts), max(p.y for p in pts)
    cx, cy = (minx + maxx) / 2, (miny + maxy) / 2
    half_w, half_h = (maxx - minx) / 2, (maxy - miny) / 2

    CHAR_W = 0.60 * size
    txt_w = max(len(t) for t, _, _ in items) * CHAR_W + 6.0

    col_gap = 10.0
    need_w = 2 * (half_w + col_gap + txt_w + 4.0)
    need_h = 2 * (half_h + 8.0)
    W = max(need_w, need_h * aspect) * 1.03
    H = W / aspect
    cam.data.ortho_scale = W
    cam.location = cam.location + cam.matrix_world.to_3x3() @ Vector((cx, cy, 0))
    bpy.context.view_layer.update()

    x_left = -half_w - col_gap
    x_right = half_w + col_gap

    rows = []
    for text, objs, side in items:
        c = bbox_center(objs)
        rows.append(dict(text=text, center=c, side=side, y=inv @ c))

    lo, hi = -H / 2 + 6.0, H / 2 - 6.0
    for side in ("left", "right"):
        col = sorted([r for r in rows if r["side"] == side], key=lambda r: -r["y"].y)
        for r in col:
            r["y"] = max(lo, min(hi, r["y"].y))
        for i in range(1, len(col)):
            if col[i - 1]["y"] - col[i]["y"] < size * 1.9:
                col[i]["y"] = col[i - 1]["y"] - size * 1.9
        if col and col[-1]["y"] < lo:
            shift = lo - col[-1]["y"]
            for r in col:
                r["y"] += shift

    made = []
    for r in rows:
        side = r["side"]
        y = r["y"] if isinstance(r["y"], float) else r["y"].y
        anchor = Vector((x_left if side == "left" else x_right, y, -420.0))
        pos = cam.matrix_world @ anchor
        objs, w, pos = label(r["text"], pos, cam, size,
                             "LEFT" if side == "left" else "RIGHT")
        made += objs
        edge = pos + cam.matrix_world.to_3x3() @ Vector((w if side == "left" else -w, 0, 0))
        made += tube("leader_" + r["text"], edge, r["center"], 0.3)
    return made


# ============================================================
# 主流程
# ============================================================
def main():
    # 只保留单份工作文件，不生成 .blend1 备份
    bpy.context.preferences.filepaths.save_version = 0
    os.makedirs(STL_DIR, exist_ok=True)
    os.makedirs(RENDER_DIR, exist_ok=True)

    bottom, top, caps = build_all()

    bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)
    print("[BLEND]", BLEND_PATH)

    export_stl(bottom, os.path.join(STL_DIR, "bottom_shell.stl"))
    export_stl(top, os.path.join(STL_DIR, "top_shell.stl"))
    export_stl(caps, os.path.join(STL_DIR, "key_caps.stl"))

    floor = setup_render()

    cam_front = make_camera("CAM_FRONT", (0, 0, 320), (0, 0, 0), ortho=112.0)
    cam_iso = make_camera("CAM_ISO", (188, -215, 168), (0, 0, 13.5), lens=62)
    cam_open = make_camera("CAM_OPEN", (-182, 128, 96), (0, 0, 14.0), lens=58)
    cam_exp = make_camera("CAM_EXPLODE", (330, -430, 215), (0, 0, 105.0), ortho=360.0)

    render_to(cam_front, os.path.join(RENDER_DIR, "01_front.png"))

    floor.hide_render = False
    render_to(cam_iso, os.path.join(RENDER_DIR, "02_iso_closed.png"))

    floor.hide_render = True
    render_to(cam_open, os.path.join(RENDER_DIR, "03_openings.png"))

    # ---- 爆炸图 ----
    floor.hide_render = True
    offs = {"bottom": 0.0, "battery": 26.0, "plate": 40.0,
            "face": 68.0, "caps": 94.0, "cover": 130.0, "screw": 165.0}
    saved = {}
    for g, objs in GROUPS.items():
        for o in objs:
            saved[o.name] = o.location.z
            o.location.z += offs.get(g, 0.0)

    all_parts = [o for objs in GROUPS.values() for o in objs]

    md = {n: o for n, o in MODULES}
    items = [("Top shell", [top], "left"),
             ("Key caps (TPU)", [caps], "left"),
             ("OLED 0.96\"", md["OLED"], "left"),
             ("3.5mm jack", md["3.5mm Jack"], "right"),
             ("microSD", md["microSD"], "right"),
             ("STM32F103", md["STM32"], "right"),
             ("ADS1292R", md["ADS1292R"], "left"),
             ("HC-08 BLE", md["HC-08"], "right"),
             ("TP4056 + USB-C", md["TP4056"], "left"),
             ("LiPo 1000mAh", md["LiPo"], "left"),
             ("Bottom shell", [bottom], "left")]
    callouts(items, cam_exp, all_parts)

    render_to(cam_exp, os.path.join(RENDER_DIR, "04_exploded.png"))

    # 还原装配态并保存
    for o in list(bpy.data.objects):
        if o.name.startswith(("LBL", "leader_")):
            bpy.data.objects.remove(o, do_unlink=True)
    for g, objs in GROUPS.items():
        for o in objs:
            o.location.z = saved[o.name]
    floor.hide_render = False
    bpy.ops.wm.save_as_mainfile(filepath=BLEND_PATH)
    # 清理 Blender 自动备份，保持「单份工作文件」
    bak = BLEND_PATH + "1"
    if os.path.exists(bak):
        os.remove(bak)
    print("[DONE] 全部产物已生成")


if __name__ == "__main__":
    main()