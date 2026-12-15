# check_no_bar.rb -- read-only check of the rebuilt macro with the fix12 M4 bar deleted and no
# bottom bar.  Macro coords = die coords - 442 um.
#   1. raw top-own 46/0 shapes in the bridge window: old full bar bbox gone, stubs and stripes stay;
#   2. merged flattened M4 (46/0): old bar middle box area, bottom bar box area (no bar added);
#   3. optional -rd orig=<original macro GDS>: M4 XOR is confined to the old bar box.
#
#   klayout -b -r check_no_bar.rb -rd file=<new gds> [-rd orig=<old gds>]
FILE = $file
ORIG = $orig
abort('usage: -rd file=<gds> [-rd orig=<gds>]') unless FILE

def flat_region(ly, top, ln, dt)
  r = RBA::Region.new
  li = ly.find_layer(ln, dt)
  r.insert(top.begin_shapes_rec(li)) if li
  r.merged
end

OLD_BAR = [1372800, 1032500, 1428500, 1033200]
MIDDLE = [1373500, 1032500, 1427800, 1033200]
BOTTOM = [1372800, 956500, 1428500, 957200]
LEG_L = [1372800, 956500, 1373500, 1032600]
LEG_R = [1427800, 956500, 1428500, 1032600]
STUB_L = [1372800, 1032500, 1373500, 1039800]
STUB_R = [1427800, 1032500, 1428500, 1033600]
CHECKS = [
  ['bottom bar box (none added)', BOTTOM], ['left leg box (none added)', LEG_L],
  ['right leg box (none added)', LEG_R], ['left stub', STUB_L], ['right stub', STUB_R],
  ['old bar middle box', MIDDLE]
]

ly = RBA::Layout.new
ly.read(FILE)
top = ly.cell('grx930_test_chip')
abort('no top cell') unless top
li = ly.find_layer(46, 0)
sh = top.shapes(li)
puts "new GDS=#{FILE} top own 46/0 shapes=#{sh.size}"
bars = 0
sh.each do |s|
  next if s.is_text
  b = s.bbox
  bars += 1 if [b.left, b.bottom, b.right, b.top] == OLD_BAR
end
puts "raw top-own 46/0 shapes with the old full bar bbox (1372800,1032500;1428500,1033200): #{bars}"
win = RBA::Box.new(1372000, 950000, 1429000, 1041000)
puts '== raw top-own 46/0 shapes intersecting the bridge window (1372000,950000;1429000,1041000)'
n = 0
sh.each do |s|
  next if s.is_text
  b = s.bbox
  next unless b.overlaps?(win)
  n += 1
  puts format('  bbox=(%d,%d;%d,%d) w=%d h=%d area=%d', b.left, b.bottom, b.right, b.top,
              b.width, b.height, s.polygon.area)
end
puts "  count=#{n}"

puts '== merged flattened M4 (46/0): boxes check'
m4 = flat_region(ly, top, 46, 0)
puts "  merged M4 polygons=#{m4.count}"
CHECKS.each do |name, c|
  b = RBA::Box.new(*c)
  hit = m4 & RBA::Region.new(b)
  bbox = hit.is_empty? ? 'none' : hit.bbox.to_s
  puts format('  %-26s box_area=%d m4_area_in_box=%d hit_bbox=%s', name, b.area, hit.area, bbox)
end

if ORIG
  ly2 = RBA::Layout.new
  ly2.read(ORIG)
  top2 = ly2.cell('grx930_test_chip')
  o4 = flat_region(ly2, top2, 46, 0)
  diff = m4 ^ o4
  mid = RBA::Region.new(RBA::Box.new(*MIDDLE))
  outside = diff - mid
  puts '== M4 XOR against the original macro, outside the old bar middle box'
  puts "  original=#{ORIG} original M4 polygons=#{o4.count}"
  puts format('  xor area=%d xor bbox=%s outside_middle_area=%d outside_middle_bbox=%s',
              diff.area, diff.is_empty? ? 'none' : diff.bbox.to_s,
              outside.area, outside.is_empty? ? 'none' : outside.bbox.to_s)
end
puts 'DONE'
$stdout.flush
exit!(0)
