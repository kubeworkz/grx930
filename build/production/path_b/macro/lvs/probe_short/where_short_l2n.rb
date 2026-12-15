# where_short_l2n.rb -- read-only independent metal-stack connectivity check with KLayout
# LayoutToNetlist, using the same source layers, connect pairs and 81/10 VDD/VSS label lookup
# as where_short.rb (all from metal_stack.rb; the datatype-4 SRC entries are absent from the
# GDS).  It extracts the metal-only netlist and compares the net cluster ids at the VDD and
# VSS label points instead of walking two regions step by step.
#
#   klayout -b -r where_short_l2n.rb -rd file=<gds>
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

load File.join(File.dirname(__FILE__), 'metal_stack.rb')
SRC = MetalStack::SRC
EDGES = MetalStack::EDGES

$stdout.sync = true
T0 = Time.now
ly = RBA::Layout.new
ly.read(FILE)
top = ly.cell('grx930_test_chip')
abort('no top cell') unless top
puts format('READ %.1f s top=%s bbox=%s dbu=%s', Time.now - T0, top.name, top.bbox.to_s, ly.dbu)

l2n = RBA::LayoutToNetlist.new(RBA::RecursiveShapeIterator.new(ly, top, []))
layers = {}
SRC.each do |name, infos|
  infos.each do |ln, dt|
    li = ly.find_layer(ln, dt)
    next if li.nil?
    r = l2n.make_polygon_layer(li, "#{name}_#{ln}_#{dt}")
    (layers[name] ||= []) << r
    puts format('  %-2s %d/%d shapes=%d', name, ln, dt, r.count)
  end
end

# intra-layer connections and same-metal datatype pairs (drawn + dummy form one region)
layers.each_value do |rs|
  rs.each { |r| l2n.connect(r) }
  rs.combination(2).each { |a, b| l2n.connect(a, b) }
end
# metal-via connections
EDGES.each do |a, b|
  layers[a].each do |ra|
    layers[b].each { |rb| l2n.connect(ra, rb) }
  end
end

puts format('CONNECT %.1f s', Time.now - T0)
l2n.extract_netlist
puts format('EXTRACT %.1f s', Time.now - T0)

lab = MetalStack.labels(ly, top)

def probe_at(l2n, rs, pos, dbu)
  pt = RBA::DPoint.new(pos.x * dbu, pos.y * dbu)
  rs.each do |r|
    n = l2n.probe_net(r, pt)
    return n if n
  end
  nil
end

nv = probe_at(l2n, layers['m5'], lab['VDD'], ly.dbu)
ns = probe_at(l2n, layers['m5'], lab['VSS'], ly.dbu)
puts "NET VDD #{nv ? [nv.to_s, nv.cluster_id].inspect : 'nil'}"
puts "NET VSS #{ns ? [ns.to_s, ns.cluster_id].inspect : 'nil'}"
if nv && ns
  same = nv.cluster_id == ns.cluster_id
  puts "RESULT #{same ? 'SAME_NET' : 'DIFFERENT_NETS'} (#{format('%.1f', Time.now - T0)} s)"
else
  puts 'RESULT NO_SEED_NET'
end
puts 'DONE'
$stdout.flush
exit!(0)
