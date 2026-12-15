# where_short_fast.rb -- read-only: same metal-stack two-colour connectivity as where_short.rb
# (same layer list, connect pairs, label lookup and helpers from metal_stack.rb),
# but expands only the newly reached polygons (frontier) instead of the whole accumulated set.
# Use when the plain probe has to exhaust a large network (no short found early).
#
#   klayout -b -r where_short_fast.rb -rd file=<gds>
FILE = $file
abort('usage: -rd file=<gds>') unless FILE

load File.join(File.dirname(__FILE__), 'metal_stack.rb')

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
  a_thr = hop(a_vis, a_thr, regs, MetalStack::EDGES)
  b_thr = hop(b_vis, b_thr, regs, MetalStack::EDGES)
  meet = MetalStack.report_meet(a_vis, b_vis, i)
  step = i if meet
  MetalStack.step_summary(a_vis, b_vis, i)
  break if meet
  if a_thr.empty? && b_thr.empty?
    MetalStack.stop_line(i)
    break
  end
end
MetalStack.result_line(meet, Time.now - T0, step)
puts 'DONE'
$stdout.flush
exit!(0)
