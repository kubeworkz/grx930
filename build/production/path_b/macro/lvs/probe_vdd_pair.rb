# probe_vdd_pair.rb -- what does the lvsdb cross-reference say about VDD, VSS and the top pins?
#
#   klayout -b -r probe_vdd_pair.rb -rd file=<report.lvsdb>
#
# Read-only: loads the lvsdb once and prints, for the top circuit:
#   * its top-level pins, and the pins whose name has VDD/VSS;
#   * every non-Match net pair (status, layout side, schematic side, pins);
#   * every net in the top circuit whose name is exactly VDD or VSS;
#   * every net name that is a comma-joined list (several labels on one net).
FILE = $file
abort('usage: -rd file=<report.lvsdb>') unless FILE

t0 = Time.now
lvs = RBA::LayoutVsSchematic.new
lvs.read(FILE)
puts format('READ %.1f s', Time.now - t0)
x = lvs.xref
abort('NO-XREF') unless x
X = RBA::NetlistCrossReference

def sname(s)
  return 'Match' if s == X::Match
  return 'MatchWithWarning' if s == X::MatchWithWarning
  return 'Mismatch' if s == X::Mismatch
  return 'NoMatch' if s == X::NoMatch
  return 'Skipped' if s == X::Skipped
  return 'None' if s == X::None
  s.to_s
end

def nname(o)
  return '(nil)' if o.nil?
  return o.expanded_name if o.respond_to?(:expanded_name)
  return o.name if o.respond_to?(:name)
  o.to_s
end

cp = nil
x.each_circuit_pair do |p|
  nm = (p.first || p.second).name
  if nm.to_s.downcase == 'grx930_test_chip'
    cp = p
    break
  end
end
abort('NO-TOP-PAIR') unless cp
puts "top: layout=#{cp.first && cp.first.name.inspect} schematic=#{cp.second && cp.second.name.inspect} status=#{sname(cp.status)}"

[[cp.first, 'layout'], [cp.second, 'schematic']].each do |c, lab|
  next unless c
  pins = []
  c.each_pin { |pin| pins << pin.name.to_s }
  sel = pins.select { |nm| nm =~ /vdd|vss/i }
  puts "#{lab} top pins=#{pins.size}; pins with VDD/VSS in the name (#{sel.size}): #{sel.first(20).inspect}"
end

puts '== non-Match net pairs in top'
count = 0
x.each_net_pair(cp) do |p|
  st = sname(p.status)
  next if st == 'Match'
  count += 1
  a = p.first
  b = p.second
  puts format('  %-10s layout=%-22s schematic=%-22s L[pins=%s] S[pins=%s]',
              st, nname(a).inspect, nname(b).inspect,
              a ? a.pin_count : '-', b ? b.pin_count : '-')
end
puts "  total non-Match net pairs: #{count}"

puts '== nets named exactly VDD or VSS (case-insensitive) in the top circuit'
[[cp.first, 'layout'], [cp.second, 'schematic']].each do |c, lab|
  next unless c
  hits = []
  c.each_net do |n|
    nm = n.name.to_s
    hits << nm if nm.casecmp('vdd').zero? || nm.casecmp('vss').zero?
  end
  puts "  #{lab}: #{hits.size} net(s) #{hits.inspect}"
end

puts '== net names that are comma-joined lists in the top circuit'
[[cp.first, 'layout'], [cp.second, 'schematic']].each do |c, lab|
  next unless c
  hits = []
  c.each_net { |n| hits << n.name.to_s if n.name.to_s.include?(',') }
  puts "  #{lab}: #{hits.size} comma-joined net name(s)"
  hits.each { |nm| puts "    #{nm.length > 160 ? nm[0, 157] + '...' : nm}" }
end

puts format('DONE %.1f s', Time.now - t0)
$stdout.flush
exit!(0)
