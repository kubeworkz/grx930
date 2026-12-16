# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Gridworkz
#
# b2_probe.rb -- read-only KLayout probe for Path B Gate B2 assembly geometry.
#
# It reads the pre-seal assembly GDS and checks:
#   C1  exactly one top cell, named chip_top; dbu 0.001; top bbox inside the die
#   C2  the macro cell grx930_test_chip is placed inside CORE_AREA at
#       (442,442), orientation N, bbox (442,442)-(3490,4680) um
#   C3  pad ring and CoB cells do not overlap the macro; pad openings 37/0
#       inside the macro bbox = 0; 74 pads and the 5 CoB cells are present
#   C4  forbidden layers 82/0, 53/0, 24/0, 96/0 have 0 shapes
#   C5  macro cell boundary is 0..3048 x 0..4238 um; no shape outside it
#   C6  wrapper PDN metal/vias inside the macro bbox = 0 except shapes inside
#       a macro pin rect from the LEF (the permitted power connections)
#
# Usage:
#   klayout -b -r build/production/path_b/assembly/b2_probe.rb \
#     -rd file=<assembly.gds> \
#     -rd lef=<macro.lef> \
#     [-rd top=chip_top] [-rd macro=grx930_test_chip] \
#     [-rd die=3932,5122] [-rd core=442,442,3490,4680] \
#     [-rd pad_count=74] [-rd pad_prefix=gf180mcu_fd_io__] \
#     [-rd cob_prefix=gf180mcu_ws_ip__]
#
# The GDS has no instance-name field in this KLayout version, so the probe
# finds the macro by its cell name and reports its cell-hierarchy path. The
# ODB instance path i_chip_core.u_core is checked by the flow log
# (OpenROAD.CheckMacroInstances and Odb.ManualMacroPlacement).
#
# Read-only. Prints PASS/FAIL lines and B2_PROBE_PASS or B2_PROBE_FAIL.
# Exit code 0 = all checks pass; 1 = at least one check fails.

METAL_LAYERS = {
  'Metal1' => [34, 0], 'Metal2' => [36, 0], 'Metal3' => [42, 0],
  'Metal4' => [46, 0], 'Metal5' => [81, 0]
}.freeze
PDN_VIAS = [[35, 0, 'Via1'], [38, 0, 'Via2'], [40, 0, 'Via3'],
            [41, 0, 'Via4']].freeze
LEF_PINS = ['i_clk', 'i_rst_n', 'i_uart_rxd', 'i_ext_irq', 'o_uart_txd',
            'o_gpio[0]', 'o_gpio[1]', 'o_gpio[2]', 'o_gpio[3]',
            'VDD', 'VSS'].freeze

$stdout.sync = true
T0 = Time.now

def out_line(s)
  puts s
end

def fail_check(ok, msg, failures)
  out_line((ok ? 'PASS ' : 'FAIL ') + msg)
  failures << msg unless ok
end

def parse_csv(s, default, expected = nil)
  val = s.nil? || s.to_s.empty? ? default : s.to_s
  arr = val.split(',').map { |x| x.strip.to_f }
  if expected && arr.size != expected
    raise "expected #{expected} comma-separated numbers, got #{val.inspect}"
  end
  arr
end

def fmt_um(v, dbu)
  format('%.3f', v * dbu)
end

def box_um(b, dbu)
  return 'none' if b.nil?
  format('(%.3f,%.3f;%.3f,%.3f)',
         b.left * dbu, b.bottom * dbu, b.right * dbu, b.top * dbu)
end

def overlap_box(a, b)
  l = [a.left, b.left].max
  d = [a.bottom, b.bottom].max
  r = [a.right, b.right].min
  t = [a.top, b.top].min
  return nil if l >= r || d >= t
  RBA::Box.new(l, d, r, t)
end

def box_gap(a, b)
  dx = if a.right < b.left
         b.left - a.right
       elsif b.right < a.left
         a.left - b.right
       else
         0
       end
  dy = if a.top < b.bottom
         b.bottom - a.top
       elsif b.top < a.bottom
         a.bottom - b.top
       else
         0
       end
  Math.sqrt(dx * dx + dy * dy)
end

# Yield the absolute transform for every element of an instance. Regular
# arrays are expanded; KLayout stores their base transform and two vectors.
def each_inst_trans(inst, parent_trans)
  if inst.is_regular_array?
    na = inst.na.to_i
    nb = inst.nb.to_i
    na = 1 if na <= 0
    nb = 1 if nb <= 0
    a = inst.a
    b = inst.b
    na.times do |i|
      nb.times do |j|
        off = RBA::Trans.new(0, false, i * a.x + j * b.x, i * a.y + j * b.y)
        yield parent_trans * inst.trans * off
      end
    end
  else
    yield parent_trans * inst.trans
  end
end

def transform_box(box, trans)
  box.transformed(trans)
end

# Walk the hierarchy for macro instances and pad-ring/CoB instances. The
# macro cell subtree is never entered, so the probe does not flatten the core.
def walk_hierarchy(cell, trans, path, ctx, stack)
  cell.each_inst do |inst|
    child = inst.cell
    cn = child.name
    cidx = child.cell_index
    if cidx == ctx[:macro_idx]
      abs = trans * inst.trans
      ctx[:macro_instances] << {
        path: path + [cn],
        trans: abs,
        array: inst.is_regular_array?,
        count: inst.is_regular_array? ? inst.size.to_i : 1,
        bbox: transform_box(child.bbox, abs)
      }
      next
    end
    if cn == ctx[:sealring_name]
      each_inst_trans(inst, trans) do |abs|
        ctx[:sealring_instances] << {
          cell: cn, path: path + [cn], trans: abs,
          bbox: transform_box(child.bbox, abs)
        }
      end
      next
    end
    if cn == ctx[:sram_name]
      each_inst_trans(inst, trans) do |abs|
        ctx[:sram_instances] << {
          cell: cn, path: path + [cn], trans: abs,
          bbox: transform_box(child.bbox, abs)
        }
      end
      next
    end
    if cn.start_with?(ctx[:pad_prefix]) || cn.start_with?(ctx[:cob_prefix])
      each_inst_trans(inst, trans) do |abs|
        rec = {
          cell: cn,
          path: path + [cn],
          trans: abs,
          bbox: transform_box(child.bbox, abs)
        }
        if cn.start_with?(ctx[:pad_prefix])
          ctx[:pad_instances] << rec
        else
          ctx[:cob_instances] << rec
        end
      end
      next
    end
    next if stack.include?(cidx)
    each_inst_trans(inst, trans) do |abs|
      stack.push(cidx)
      walk_hierarchy(child, abs, path + [cn], ctx, stack)
      stack.pop
    end
  end
end

# Collect each own shape in a cell (and its descendants) that lands in box.
# The macro subtree is skipped by cell index. Used with pruned box tests so
# the macro's millions of shapes are never flattened.
def collect_shapes_in_box(cell, trans, box, box_region, layer_infos, out,
                          path, skip_idx, stack, depth = 0)
  return if depth > 30
  layer_infos.each do |li, lname|
    sh = cell.shapes(li)
    sh.each do |s|
      next if s.is_text?
      poly = s.polygon
      next if poly.nil?
      p = poly.transformed(trans)
      next if overlap_box(p.bbox, box).nil?
      reg = RBA::Region.new(p) & box_region
      next if reg.is_empty?
      out << { layer: li, layer_name: lname, path: path, region: reg }
    end
  end
  cell.each_inst do |inst|
    child = inst.cell
    next if skip_idx && child.cell_index == skip_idx
    # The seal ring is added after B2 and the demo SRAM must be absent;
    # neither subtree is wrapper PDN geometry, and both are too large to
    # flatten here. The SRAM instance count is checked separately.
    next if child.name == 'sealring' ||
            child.name == 'gf180mcu_fd_ip_sram__sram512x8m8wm1'
    next if stack.include?(child.cell_index)
    each_inst_trans(inst, trans) do |abs|
      cb = transform_box(child.bbox, abs)
      next if overlap_box(cb, box).nil?
      stack.push(child.cell_index)
      collect_shapes_in_box(child, abs, box, box_region, layer_infos, out,
                            path + [child.name], skip_idx, stack, depth + 1)
      stack.pop
    end
  end
end

def parse_lef_pins(lef_file, dbu)
  pins = {}
  cur = nil
  layer = nil
  File.foreach(lef_file) do |line|
    t = line.strip
    if t.start_with?('PIN ')
      cur = t.split(/\s+/)[1]
      pins[cur] ||= []
      layer = nil
    elsif cur && t.start_with?('END ')
      cur = nil if t.split(/\s+/)[1] == cur
      layer = nil if cur.nil?
    elsif cur && t.start_with?('LAYER ')
      layer = t.split(/\s+/)[1].sub(/;$/, '')
    elsif cur && t.start_with?('RECT ')
      vals = t.sub(/\ARECT\s+/, '').sub(/;.*$/, '').split(/\s+/).map(&:to_f)
      next unless vals.size == 4 && layer && METAL_LAYERS[layer]
      x1, y1, x2, y2 = vals.map { |v| (v / dbu).round }
      pins[cur] << {
        layer: METAL_LAYERS[layer],
        box: RBA::Box.new([x1, x2].min, [y1, y2].min,
                          [x1, x2].max, [y1, y2].max)
      }
    end
  end
  pins
end

def count_layer_shapes(cell, li, memo)
  return memo[cell.cell_index] if memo.key?(cell.cell_index)
  n = 0
  cell.shapes(li).each { |s| n += 1 unless s.is_text? }
  cell.each_inst do |inst|
    mult = inst.is_regular_array? ? inst.size.to_i : 1
    n += mult * count_layer_shapes(inst.cell, li, memo)
  end
  memo[cell.cell_index] = n
  n
end

def main
  failures = []
  if $file.nil? || $file.to_s.empty?
    out_line('FAIL usage: -rd file=<assembly.gds> is required')
    return 1
  end

  file = $file.to_s
  lef_file = $lef && !$lef.to_s.empty? ? $lef.to_s : nil
  top_name = $top && !$top.to_s.empty? ? $top.to_s : 'chip_top'
  macro_name = $macro && !$macro.to_s.empty? ? $macro.to_s : 'grx930_test_chip'
  pad_prefix = $pad_prefix && !$pad_prefix.to_s.empty? ? $pad_prefix.to_s : 'gf180mcu_fd_io__'
  cob_prefix = $cob_prefix && !$cob_prefix.to_s.empty? ? $cob_prefix.to_s : 'gf180mcu_ws_ip__'
  pad_count_expected = ($pad_count || 74).to_i

  ly = RBA::Layout.new
  ly.read(file)
  dbu = ly.dbu
  out_line "READ file=#{file} dbu=#{dbu} cells=#{ly.cells}"

  die_w_um, die_h_um = parse_csv($die, '3932,5122', 2)
  core_um = parse_csv($core, '442,442,3490,4680', 4)
  die_box = RBA::Box.new(0, 0, (die_w_um / dbu).round, (die_h_um / dbu).round)
  core_box = RBA::Box.new((core_um[0] / dbu).round, (core_um[1] / dbu).round,
                          (core_um[2] / dbu).round, (core_um[3] / dbu).round)
  macro_w = core_box.right - core_box.left
  macro_h = core_box.top - core_box.bottom
  macro_local_box = RBA::Box.new(0, 0, macro_w, macro_h)

  # ---- C1: top cell, dbu, top bbox inside the die -------------------------
  fail_check((dbu - 0.001).abs < 1e-9, "dbu is 0.001 um (got #{dbu})", failures)
  tops = ly.top_cells.map(&:name)
  out_line "TOP_CELLS #{tops.inspect}"
  fail_check(tops == [top_name], "exactly one top cell named #{top_name}", failures)
  top = ly.cell(top_name)
  if top.nil?
    out_line "FAIL no top cell #{top_name}"
    failures << 'no top cell'
    return 1
  end
  top_bbox = top.bbox
  out_line "TOP_BBOX_DBU #{top_bbox.left},#{top_bbox.bottom},#{top_bbox.right},#{top_bbox.top}"
  out_line "TOP_BBOX_UM #{box_um(top_bbox, dbu)}"
  inside_die = top_bbox.left >= die_box.left && top_bbox.bottom >= die_box.bottom &&
               top_bbox.right <= die_box.right && top_bbox.top <= die_box.top
  fail_check(inside_die, "top bbox inside die #{box_um(die_box, dbu)}", failures)

  macro_cell = ly.cell(macro_name)
  if macro_cell.nil?
    fail_check(false, "macro cell #{macro_name} exists", failures)
  end
  ctx = {
    macro_idx: macro_cell ? macro_cell.cell_index : -1,
    macro_instances: [], pad_instances: [], cob_instances: [],
    sram_instances: [], sram_name: 'gf180mcu_fd_ip_sram__sram512x8m8wm1',
    sealring_instances: [], sealring_name: 'sealring',
    pad_prefix: pad_prefix, cob_prefix: cob_prefix
  }
  walk_hierarchy(top, RBA::Trans.new(0, false, 0, 0), [top_name], ctx,
                 [top.cell_index])

  # ---- C2 and C5: macro cell boundary and placement -----------------------
  macro_instances = ctx[:macro_instances]
  out_line "MACRO_INSTANCES #{macro_instances.size}"
  macro_rec = nil
  if macro_cell
    mbb = macro_cell.bbox
    out_line "MACRO_CELL #{macro_name} bbox_dbu=#{mbb.left},#{mbb.bottom},#{mbb.right},#{mbb.top}"
    out_line "MACRO_CELL_UM #{box_um(mbb, dbu)}"
    fail_check(mbb.left == 0 && mbb.bottom == 0 &&
               mbb.right == macro_local_box.right && mbb.top == macro_local_box.top,
               "macro cell boundary is #{box_um(macro_local_box, dbu)}", failures)
  end
  if macro_instances.size == 1
    macro_rec = macro_instances.first
    i = macro_rec
    out_line "MACRO_PLACEMENT path=#{i[:path].join('>')} trans=#{i[:trans]} " \
             "bbox_um=#{box_um(i[:bbox], dbu)} array=#{i[:array]}"
    fail_check(!i[:array] && i[:count] == 1, 'macro instance is a single instance', failures)
    origin_ok = i[:trans].disp.x == core_box.left && i[:trans].disp.y == core_box.bottom
    fail_check(origin_ok, "macro origin is (#{fmt_um(core_box.left, dbu)},#{fmt_um(core_box.bottom, dbu)}) um", failures)
    orient_ok = i[:trans].rot == 0 && !i[:trans].is_mirror? && i[:trans].angle == 0
    fail_check(orient_ok, 'macro orientation is N (no rotation or mirror)', failures)
    fail_check(i[:bbox] == core_box,
               "macro placement bbox is #{box_um(core_box, dbu)}", failures)
  else
    macro_instances.each do |i|
      out_line "MACRO_FOUND path=#{i[:path].join('>')} trans=#{i[:trans]} " \
               "bbox_um=#{box_um(i[:bbox], dbu)} array=#{i[:array]}"
    end
    fail_check(false, 'exactly one macro instance exists', failures)
  end
  macro_bbox = macro_rec ? macro_rec[:bbox] : core_box
  macro_trans = macro_rec ? macro_rec[:trans] : nil

  # ---- C3: pad ring / CoB overlap, pad count, CoB positions, openings ----
  pad_all = ctx[:pad_instances]
  cob_all = ctx[:cob_instances]
  real_pad_re = /__(fill|cor)/
  pad_real = pad_all.reject { |r| r[:cell] =~ real_pad_re }
  out_line "PAD_RING_INSTANCES all=#{pad_all.size} pads=#{pad_real.size}"
  fail_check(pad_real.size == pad_count_expected,
             "pad count is #{pad_count_expected} (got #{pad_real.size})", failures)
  fail_check(cob_all.size == 5, '5 CoB cells are present', failures)
  out_line "SRAM_INSTANCES #{ctx[:sram_instances].size}"
  fail_check(ctx[:sram_instances].empty?,
             '0 demo SRAM instances existing', failures)
  out_line "SEALRING_INSTANCES #{ctx[:sealring_instances].size}"
  fail_check(ctx[:sealring_instances].empty?,
             '0 sealring instances in pre-seal assembly', failures)

  expected_cob = {
    'gf180mcu_ws_ip__qrcode_id' => [26.0, 26.0],
    'gf180mcu_ws_ip__shuttle_id' => [26.0, 175.6],
    'gf180mcu_ws_ip__project_id' => [175.6, 26.0],
    'gf180mcu_ws_ip__marker' => [3651.0, 4841.0],
    'gf180mcu_ws_ip__logo' => [26.0, 4952.75]
  }
  expected_cob.each do |cname, pt|
    matches = cob_all.select { |r| r[:cell] == cname }
    if matches.size == 1
      r = matches.first
      ex = (pt[0] / dbu).round
      ey = (pt[1] / dbu).round
      # The template CoB locations are the placed bbox lower-left corner.
      # For an E-orientation cell (shuttle_id) this differs from the origin.
      ok = r[:bbox].left == ex && r[:bbox].bottom == ey
      fail_check(ok, "CoB #{cname} at (#{pt[0]},#{pt[1]}) um bbox lower-left " \
                     "(got #{fmt_um(r[:bbox].left, dbu)},#{fmt_um(r[:bbox].bottom, dbu)}; trans=#{r[:trans]})",
                 failures)
    else
      fail_check(false, "CoB #{cname} present once (got #{matches.size})", failures)
    end
  end

  macro_box_region = RBA::Region.new(macro_bbox)
  pad_overlap = []
  min_gap = nil
  (pad_all + cob_all).each do |r|
    ov = overlap_box(r[:bbox], macro_bbox)
    gap = box_gap(r[:bbox], macro_bbox)
    min_gap = gap if min_gap.nil? || gap < min_gap
    next if ov.nil?
    pad_overlap << r
  end
  out_line "PAD_RING_MIN_BBOX_GAP_UM #{min_gap.nil? ? 'n/a' : format('%.3f', min_gap * dbu)}"
  # Exact shape check only for pad/CoB instances whose bbox touches the macro.
  pad_shape_hits = []
  all_layer_infos = ly.layer_indexes.map { |li| [li, "#{ly.get_info(li).layer}/#{ly.get_info(li).datatype}"] }
  pad_overlap.each do |r|
    cell = ly.cell(r[:cell])
    next if cell.nil?
    active = []
    collect_shapes_in_box(cell, r[:trans], macro_bbox, macro_box_region,
                          all_layer_infos, active, [r[:cell]], nil, [], 0)
    pad_shape_hits.concat(active)
  end
  pad_hit_area = pad_shape_hits.reduce(0) { |s, h| s + h[:region].area }
  out_line "PAD_RING_BBOX_OVERLAP_INSTANCES #{pad_overlap.size} SHAPE_HITS #{pad_shape_hits.size}"
  out_line "PAD_RING_OVERLAP_AREA_UM2 #{format('%.3f', pad_hit_area * dbu * dbu)}"
  pad_shape_hits.first(10).each do |h|
    out_line "  PAD_OVERLAP path=#{h[:path].join('>')} layer=#{h[:layer_name]} " \
             "area_um2=#{format('%.3f', h[:region].area * dbu * dbu)}"
  end
  fail_check(pad_shape_hits.empty?,
             'no overlap between macro and pad ring/CoB cells', failures)

  # Pad openings 37/0 inside the macro bbox must be 0.
  opening_hits = []
  li37 = ly.find_layer(37, 0)
  if li37
    collect_shapes_in_box(top, RBA::Trans.new(0, false, 0, 0), macro_bbox,
                          macro_box_region, [[li37, '37/0']], opening_hits,
                          [top_name], macro_cell ? macro_cell.cell_index : nil,
                          [top.cell_index], 0)
  end
  opening_area = opening_hits.reduce(0) { |s, h| s + h[:region].area }
  out_line "PAD_OPENINGS_37_0_IN_MACRO_BBOX shapes=#{opening_hits.size} " \
           "area_um2=#{format('%.3f', opening_area * dbu * dbu)}"
  fail_check(opening_hits.empty?, '0 pad-opening 37/0 shapes inside the macro bbox', failures)

  # ---- C4: forbidden layers ------------------------------------------------
  forbidden = [[82, 0], [53, 0], [24, 0], [96, 0]]
  forbidden.each do |ln, dt|
    li = ly.find_layer(ln, dt)
    n = li ? count_layer_shapes(top, li, {}) : 0
    out_line "FORBIDDEN #{ln}/#{dt} shapes=#{n}"
    fail_check(n == 0, "forbidden layer #{ln}/#{dt} has 0 shapes", failures)
  end

  # ---- C6: wrapper PDN inside macro bbox vs LEF pin rectangles ------------
  pdn_pairs = METAL_LAYERS.map { |name, (ln, dt)| [ln, dt, name] } + PDN_VIAS
  pdn_layer_infos = []
  pdn_pairs.each do |ln, dt, name|
    li = ly.find_layer(ln, dt)
    pdn_layer_infos << [li, name] if li
  end
  pdn_shapes = []
  skip_idx = macro_cell ? macro_cell.cell_index : nil
  collect_shapes_in_box(top, RBA::Trans.new(0, false, 0, 0), macro_bbox,
                        macro_box_region, pdn_layer_infos, pdn_shapes,
                        [top_name], skip_idx, [top.cell_index], 0)
  out_line "PDN_WRAPPER_SHAPES_IN_MACRO_BBOX #{pdn_shapes.size}"

  allowed_regions = {}
  lef_pin_rects = 0
  if lef_file.nil? || !File.exist?(lef_file)
    fail_check(false, "LEF file present: #{lef_file || '(not given with -rd lef=...)'}", failures)
    out_line 'LEF_PIN_RECTS 0 (LEF missing)'
  else
    pins = parse_lef_pins(lef_file, dbu)
    pins.each_value { |rows| lef_pin_rects += rows.size }
    out_line "LEF_PIN_RECTS #{lef_pin_rects} from #{lef_file}"
    pin_names = pins.keys.sort
    pins_ok = pins.size == LEF_PINS.size && pin_names == LEF_PINS.sort &&
              LEF_PINS.all? { |p| pins[p] && !pins[p].empty? }
    fail_check(pins_ok,
               "LEF declares the 11 macro pins with rects (got #{pins.size} pins, " \
               "#{lef_pin_rects} rects)", failures)
    origin = macro_trans ? macro_trans : RBA::Trans.new(0, false, core_box.left, core_box.bottom)
    pins.each_value do |rows|
      rows.each do |r|
        li = ly.find_layer(r[:layer][0], r[:layer][1])
        next unless li
        b = transform_box(r[:box], origin)
        allowed_regions[li] ||= RBA::Region.new
        allowed_regions[li].insert(b)
      end
    end
  end

  pdn_bad = []
  pdn_ok = []
  pdn_shapes.each do |sh|
    allowed = allowed_regions[sh[:layer]]
    if allowed
      unless allowed.is_empty?
        good = sh[:region] & allowed
        pdn_ok << [sh, good] unless good.is_empty?
      end
      bad = sh[:region] - allowed
    else
      bad = sh[:region]
    end
    pdn_bad << [sh, bad] unless bad.is_empty?
  end
  bad_area = pdn_bad.reduce(0) { |s, pair| s + pair[1].area }
  out_line "PDN_ALLOWED_TOUCH_SHAPES #{pdn_ok.size} PDN_VIOLATING_SHAPES #{pdn_bad.size} " \
           "PDN_VIOLATING_AREA_UM2 #{format('%.3f', bad_area * dbu * dbu)}"
  pdn_ok.each do |sh, good|
    out_line "  PDN_ALLOWED path=#{sh[:path].join('>')} layer=#{sh[:layer_name]} " \
             "bbox_um=#{box_um(good.bbox, dbu)} area_um2=#{format('%.3f', good.area * dbu * dbu)}"
  end
  pdn_bad.first(12).each do |sh, bad|
    out_line "  PDN_BAD path=#{sh[:path].join('>')} layer=#{sh[:layer_name]} " \
             "bbox_um=#{box_um(bad.bbox, dbu)} area_um2=#{format('%.3f', bad.area * dbu * dbu)}"
  end
  fail_check(pdn_bad.empty?,
             'no wrapper PDN metal/via inside the macro bbox outside macro pin rects', failures)

  out_line "SUMMARY checks_failed=#{failures.size} elapsed=#{format('%.1f', Time.now - T0)} s"
  if failures.empty?
    out_line 'B2_PROBE_PASS'
    0
  else
    out_line "B2_PROBE_FAIL (#{failures.size} checks)"
    1
  end
end

rc = 1
begin
  rc = main
rescue StandardError => e
  out_line "FAIL probe error: #{e.class}: #{e.message}"
  e.backtrace.first(6).each { |b| out_line "  #{b}" }
  rc = 1
ensure
  $stdout.flush
  exit!(rc)
end
