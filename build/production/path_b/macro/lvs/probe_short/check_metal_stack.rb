# check_metal_stack.rb -- read-only checks of the MetalStack error paths in probe_short:
#   1. read_top aborts with 'no top cell' when the GDS has no grx930_test_chip cell;
#   2. labels aborts with 'missing VDD/VSS label' when no VDD/VSS text is present;
#   3. labels aborts the same when only VDD is present (missing VSS);
#   4. labels aborts the same when only VSS is present (missing VDD);
#   5. labels returns both positions when VDD and VSS are both present (control).
# The layouts are synthetic; the top-cell fixture is written to a temp dir.
#
#   klayout -b -r check_metal_stack.rb
require 'stringio'
require 'tmpdir'

load File.join(File.dirname(__FILE__), 'metal_stack.rb')

$stdout.sync = true

# Run the block and capture the SystemExit from abort; return whether it aborted as wanted.
def expect_abort(name, want)
  old = $stderr
  buf = StringIO.new
  $stderr = buf
  status = nil
  msg = nil
  begin
    yield
  rescue SystemExit => e
    status = e.status
    msg = e.message
  ensure
    $stderr = old
  end
  ok = status == 1 && msg == want && buf.string == "#{want}\n"
  puts format('CHECK %-32s %s status=%s message=%s', name, ok ? 'PASS' : 'FAIL',
              status.inspect, msg.inspect)
  ok
end

# Build a layout with the top cell and optional 81/10 texts [[str, x, y], ...].
def label_layout(texts)
  ly = RBA::Layout.new
  top = ly.create_cell(MetalStack::TOP)
  unless texts.empty?
    li = ly.layer(*MetalStack::LABEL_LAYER)
    texts.each do |str, x, y|
      top.shapes(li).insert(RBA::Text.new(str, RBA::Trans.new(x, y)))
    end
  end
  [ly, top]
end

fails = 0

Dir.mktmpdir('metal_stack_check') do |dir|
  file = File.join(dir, 'missing_top.gds')
  ly = RBA::Layout.new
  ly.create_cell('other')
  ly.write(file)
  ok = expect_abort('read_top missing top cell', 'no top cell') do
    MetalStack.read_top(file, Time.now)
  end
  fails += 1 unless ok
end

ly, top = label_layout({})
ok = expect_abort('labels no VDD/VSS text', 'missing VDD/VSS label') do
  MetalStack.labels(ly, top)
end
fails += 1 unless ok

ly, top = label_layout([['VDD', 500, 8800]])
ok = expect_abort('labels VDD only (no VSS)', 'missing VDD/VSS label') do
  MetalStack.labels(ly, top)
end
fails += 1 unless ok

ly, top = label_layout([['VSS', 500, 4230640]])
ok = expect_abort('labels VSS only (no VDD)', 'missing VDD/VSS label') do
  MetalStack.labels(ly, top)
end
fails += 1 unless ok

ly, top = label_layout([['VDD', 500, 8800], ['VSS', 500, 4230640]])
lab = MetalStack.labels(ly, top)
ok = lab['VDD'].x == 500 && lab['VDD'].y == 8800 &&
     lab['VSS'].x == 500 && lab['VSS'].y == 4230640
puts format('CHECK %-32s %s VDD=(%d,%d) VSS=(%d,%d)', 'labels both present (control)',
            ok ? 'PASS' : 'FAIL', lab['VDD'].x, lab['VDD'].y, lab['VSS'].x, lab['VSS'].y)
fails += 1 unless ok

puts fails.zero? ? 'ALL CHECKS PASS' : "FAILED #{fails}"
puts 'DONE'
$stdout.flush
exit!(fails.zero? ? 0 : 1)
