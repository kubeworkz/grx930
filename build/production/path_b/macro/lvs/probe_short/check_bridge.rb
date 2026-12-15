# check_bridge.rb -- read-only, top cell of the macro GDS:
#   1. raw top-cell M4 (46/0) shapes near the bridge at macro (1372.8..1428.5, 1032.5..1033.2) um;
#   2. virtual cut of the raw bar shape in the merged flattened M4: do the four stripes split?
#   3. the top-own via3 (40/0) shapes: overlap with merged flattened M3 (42/0) and M4 (46/0).
#
#   klayout -b -r check_bridge.rb -rd file=<gds>
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

def flat_region(ly, top, ln, dt)
  r = RBA::Region.new
  li = ly.find_layer(ln, dt)
  r.insert(top.begin_shapes_rec(li)) if li
  r.merged
end

def holder(reg, x, y)
  box = RBA::Region.new(RBA::Box.new(x, y, x + 1, y + 1))
  hit = reg.interacting(box)
  hit.is_empty? ? 'none' : hit.bbox.to_s
end

ly = RBA::Layout.new
ly.read(FILE)
top = ly.cell('grx930_test_chip')
abort('no top cell') unless top
li = ly.find_layer(46, 0)
sh = top.shapes(li)
bridge = RBA::Box.new(1372800, 1032500, 1428500, 1033200)
puts "top own 46/0 shapes=#{sh.size}"
n = 0
raw = 0
sh.each do |s|
  next if s.is_text
  raw += 1
end
puts "top own 46/0 polygons=#{raw}"
puts '== raw top 46/0 shapes intersecting the bridge inner window (1372800..1428500, 1032500..1033200)'
sh.each do |s|
  next if s.is_text
  b = s.bbox
  next unless b.overlaps?(bridge)
  n += 1
  puts format('  bbox=(%d,%d;%d,%d) w=%d h=%d area=%d', b.left, b.bottom, b.right, b.top,
              b.width, b.height, s.polygon.area)
end
puts "  count=#{n}"
puts '== raw top 46/0 shapes with x in 1370000..1430000 and height > 1000000 (M4 stripes)'
sh.each do |s|
  next if s.is_text
  b = s.bbox
  next unless b.left >= 1370000 && b.right <= 1430000 && b.height > 1000000
  puts format('  bbox=(%d,%d;%d,%d) w=%d h=%d', b.left, b.bottom, b.right, b.top, b.width, b.height)
end
puts '== raw top 46/0 long horizontal bars (w > 20000, h < 2000)'
bar_poly = nil
sh.each do |s|
  next if s.is_text
  b = s.bbox
  next unless b.width > 20000 && b.height < 2000
  puts format('  bbox=(%d,%d;%d,%d) w=%d h=%d', b.left, b.bottom, b.right, b.top, b.width, b.height)
  bar_poly = s.polygon
end

puts '== merged flattened M4 (46/0): virtual cut of the raw bar shape'
abort('no bar shape') unless bar_poly
m4 = flat_region(ly, top, 46, 0)
m4c = m4 - RBA::Region.new(bar_poly)
puts "  merged M4 polygons before cut=#{m4.count} after cut=#{m4c.count}"
[[1379280, 'VSS x=1378.48..1380.08'], [1394280, 'VDD x=1393.48..1395.08'],
 [1409280, 'VSS x=1408.48..1410.08'], [1424280, 'VDD x=1423.48..1425.08']].each do |x, name|
  puts format('  y=2000 um on %-22s before=%s after=%s', name, holder(m4, x, 2000000),
              holder(m4c, x, 2000000))
end

puts '== top-own 40/0 via3 shapes: overlap with merged flattened M3 (42/0) and M4 (46/0)'
m3 = flat_region(ly, top, 42, 0)
v3li = ly.find_layer(40, 0)
vcnt = 0
if v3li
  top.shapes(v3li).each do |s|
    next if s.is_text
    b = s.bbox
    box = RBA::Region.new(b)
    vcnt += 1
    puts format('  via3 bbox=(%d,%d;%d,%d) area=%d overlap_m3=%d overlap_m4=%d', b.left, b.bottom,
                b.right, b.top, b.area, (m3 & box).area, (m4 & box).area)
  end
end
puts "  count=#{vcnt}"
puts 'DONE'
$stdout.flush
exit!(0)
