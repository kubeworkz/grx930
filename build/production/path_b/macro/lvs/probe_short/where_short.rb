# where_short.rb -- read-only: where does the metal stack join the VDD rail to the VSS rail?
#
#   klayout -b -r where_short.rb -rd file=<gds>
#
# Reads the macro GDS, flattens the top cell's shapes on the metal and via layers, and grows
# the set of shapes reachable from the VDD boundary label and from the VSS boundary label one
# connect step at a time (the metal-layer connect pairs of the LVS deck's general_connections.lvs,
# held in metal_stack.rb with the layer list, label lookup and load/seed helpers;
# the res/fusetop masks, contacts, active, poly and wells are not applied).  The first layer on
# which the two sets intersect holds the joining shape.
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

load File.join(File.dirname(__FILE__), 'metal_stack.rb')
EDGES = MetalStack::EDGES
ORDER = MetalStack::ORDER

T0 = Time.now
ly, top = MetalStack.read_top(FILE, T0)
regs = MetalStack.load_regions(ly, top)
lab = MetalStack.labels(ly, top)

def expand(cur, regs, edges)
  grew = false
  edges.each do |a, b|
    [[a, b], [b, a]].each do |from, to|
      src = cur[from]
      next if src.nil? || src.is_empty?
      nv = regs[to].interacting(src)
      next if nv.is_empty?
      old = cur[to]
      if old.nil? || old.is_empty?
        cur[to] = nv
        grew = true
      else
        add = nv.not(old)
        next if add.is_empty?
        cur[to] = old | nv
        grew = true
      end
    end
  end
  grew
end

a = { 'm5' => MetalStack.seed_at(regs['m5'], lab['VDD']) }
b = { 'm5' => MetalStack.seed_at(regs['m5'], lab['VSS']) }
puts format('SEED VDD m5 polygons=%d bbox=%s', a['m5'].count, a['m5'].bbox.to_s)
puts format('SEED VSS m5 polygons=%d bbox=%s', b['m5'].count, b['m5'].bbox.to_s)
meet = nil
80.times do |i|
  ga = expand(a, regs, EDGES)
  gb = expand(b, regs, EDGES)
  ORDER.each do |l|
    next unless a[l] && b[l]
    inter = a[l] & b[l]
    next if inter.is_empty?
    puts format('MEET step=%d layer=%s polygons=%d', i, l, inter.count)
    k = 0
    inter.each do |p|
      k += 1
      bb = p.bbox
      puts format('  MEETPOLY %-2s bbox=(%d,%d;%d,%d)', l, bb.left, bb.bottom, bb.right, bb.top)
      break if k >= 20
    end
    meet = l
    break
  end
  break if meet
  unless ga || gb
    puts format('STOP step=%d no growth', i)
    break
  end
  if (i % 5).zero?
    pa = ORDER.map { |l| a[l] ? "#{l}=#{a[l].count}" : nil }.compact.join(' ')
    pb = ORDER.map { |l| b[l] ? "#{l}=#{b[l].count}" : nil }.compact.join(' ')
    puts format('  step=%d A[%s] B[%s]', i, pa, pb)
  end
end
puts "RESULT #{meet ? "MEET_LAYER #{meet}" : 'NO_METAL_MEET'} (#{format('%.1f', Time.now - T0)} s)"

puts 'DONE'
$stdout.flush
exit!(0)
