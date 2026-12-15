# gds_layers.rb -- read-only: top-cell shape counts per GDS layer (own shapes, no children).
#
#   klayout -b -r gds_layers.rb -rd file=<gds>
FILE = $file
abort('usage: -rd file=<gds>') unless FILE
ly = RBA::Layout.new
ly.read(FILE)
puts "dbu=#{ly.dbu} cells=#{ly.cells}"
top = ly.cell('grx930_test_chip')
abort('no top cell') unless top
puts "top bbox=#{top.bbox}"
puts '== top cell shapes (own shapes, no children)'
ly.layer_indexes.each do |li|
  sh = top.shapes(li)
  next if sh.size == 0
  n = 0
  nt = 0
  bb = nil
  sh.each do |s|
    if s.is_text
      nt += 1
    else
      n += 1
      b = s.bbox
      bb = bb ? (bb + b) : b
    end
  end
  info = ly.get_info(li)
  puts format('  %-8s shapes=%-9d texts=%-7d bbox=%s', "#{info.layer}/#{info.datatype}", n, nt, bb.to_s)
end
puts 'DONE'
$stdout.flush
exit!(0)
