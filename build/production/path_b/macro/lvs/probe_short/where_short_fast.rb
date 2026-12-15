# where_short_fast.rb -- read-only: same metal-stack two-colour connectivity as where_short.rb
# (same layer list, connect pairs, label lookup and helpers from metal_stack.rb),
# but expands only the newly reached polygons (frontier) instead of the whole accumulated set.
# Use when the plain probe has to exhaust a large network (no short found early).
#
#   klayout -b -r where_short_fast.rb -rd file=<gds>
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

load File.join(File.dirname(__FILE__), 'metal_stack.rb')
EDGES = MetalStack::EDGES
ORDER = MetalStack::ORDER

$stdout.sync = true
T0 = Time.now
ly, top = MetalStack.read_top(FILE, T0)
regs = MetalStack.load_regions(ly, top)
lab = MetalStack.labels(ly, top)

a_vis = { 'm5' => MetalStack.seed_at(regs['m5'], lab['VDD']) }
b_vis = { 'm5' => MetalStack.seed_at(regs['m5'], lab['VSS']) }
a_thr = a_vis.dup
b_thr = b_vis.dup
puts format('SEED VDD m5 polygons=%d bbox=%s', a_vis['m5'].count, a_vis['m5'].bbox.to_s)
puts format('SEED VSS m5 polygons=%d bbox=%s', b_vis['m5'].count, b_vis['m5'].bbox.to_s)

# One frontier hop for one colour; returns the new frontier polygons.
def hop(vis, thr, regs, edges)
  nxt = {}
  edges.each do |a, b|
    [[a, b], [b, a]].each do |from, to|
      f = thr[from]
      next if f.nil? || f.is_empty?
      nv = regs[to].interacting(f)
      next if nv.is_empty?
      old = vis[to]
      add = old.nil? || old.is_empty? ? nv : nv.not(old)
      next if add.is_empty?
      vis[to] = old.nil? || old.is_empty? ? add : (old | add)
      nxt[to] = nxt[to] ? (nxt[to] | add) : add
    end
  end
  nxt
end

meet = nil
step = nil
maxsteps = ($maxsteps || 80).to_i
maxsteps.times do |i|
  a_thr = hop(a_vis, a_thr, regs, EDGES)
  b_thr = hop(b_vis, b_thr, regs, EDGES)
  ORDER.each do |l|
    next unless a_vis[l] && b_vis[l]
    inter = a_vis[l] & b_vis[l]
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
    step = i
    break
  end
  pa = ORDER.map { |l| a_vis[l] ? "#{l}=#{a_vis[l].count}" : nil }.compact.join(' ')
  pb = ORDER.map { |l| b_vis[l] ? "#{l}=#{b_vis[l].count}" : nil }.compact.join(' ')
  puts format('  step=%d A[%s] B[%s]', i, pa, pb)
  break if meet
  if a_thr.empty? && b_thr.empty?
    puts format('STOP step=%d no growth', i)
    break
  end
end
puts "RESULT #{meet ? "MEET_LAYER #{meet} step=#{step}" : 'NO_METAL_MEET'} (#{format('%.1f', Time.now - T0)} s)"
puts 'DONE'
$stdout.flush
exit!(0)
