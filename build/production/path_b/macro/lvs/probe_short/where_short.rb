# where_short.rb -- read-only: where does the metal stack join the VDD rail to the VSS rail?
#
#   klayout -b -r where_short.rb -rd file=<gds>
#
# Reads the macro GDS, flattens the top cell's shapes on the metal and via layers, and grows
# the set of shapes reachable from the VDD boundary label and from the VSS boundary label one
# connect step at a time (the metal-layer connect pairs of the LVS deck's general_connections.lvs;
# the res/fusetop masks, contacts, active, poly and wells are not applied).  The first layer on
# which the two sets intersect holds the joining shape.
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

T0 = Time.now
ly = RBA::Layout.new
ly.read(FILE)
top = ly.cell('grx930_test_chip')
abort('no top cell') unless top
puts format('READ %.1f s top=%s bbox=%s', Time.now - T0, top.name, top.bbox.to_s)

# metal layer pairs as in rule_decks/general_connections.lvs (5LM); drawn + dummy layers
SRC = {
  'm1' => [[34, 0], [34, 4]], 'm2' => [[36, 0], [36, 4]], 'm3' => [[42, 0], [42, 4]],
  'm4' => [[46, 0], [46, 4]], 'm5' => [[81, 0], [81, 4]],
  'v1' => [[35, 0]], 'v2' => [[38, 0]], 'v3' => [[40, 0]], 'v4' => [[41, 0]]
}
EDGES = [%w[m1 v1], %w[v1 m2], %w[m2 v2], %w[v2 m3], %w[m3 v3], %w[v3 m4], %w[m4 v4], %w[v4 m5]]
ORDER = %w[m1 v1 m2 v2 m3 v3 m4 v4 m5]

regs = {}
SRC.each do |name, infos|
  r = RBA::Region.new
  infos.each do |ln, dt|
    li = ly.find_layer(ln, dt)
    next if li.nil?
    r.insert(top.begin_shapes_rec(li))
  end
  regs[name] = r.merged
  puts format('  %-2s shapes=%-8d merged=%-8d bbox=%s', name, r.count, regs[name].count,
              regs[name].bbox.to_s)
end

# boundary labels on 81/10 (top cell's own texts)
lab = {}
li = ly.find_layer(81, 10)
if li
  top.shapes(li).each do |s|
    next unless s.is_text
    t = s.text
    str = t.string
    next unless %w[VDD VSS].include?(str)
    pos = t.trans.disp
    lab[str] = pos
    puts "LABEL #{str} at #{pos.x} #{pos.y}"
  end
end
abort('missing VDD/VSS label') unless lab['VDD'] && lab['VSS']

def seed_at(reg, pt)
  box = RBA::Region.new(RBA::Box.new(pt.x, pt.y, pt.x + 2, pt.y + 2))
  reg.interacting(box)
end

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

a = { 'm5' => seed_at(regs['m5'], lab['VDD']) }
b = { 'm5' => seed_at(regs['m5'], lab['VSS']) }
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
