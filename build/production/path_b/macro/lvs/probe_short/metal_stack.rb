# metal_stack.rb -- shared metal-stack layer list, via edges, 81/10 label lookup, GDS top-cell
# read, metal region loading and seed helper for the where_short*.rb probes (read-only, no
# layout side effects).
#
# Loaded by where_short.rb, where_short_fast.rb and where_short_l2n.rb:
#   load File.join(File.dirname(__FILE__), 'metal_stack.rb')
#
# The layer table and connect pairs follow rule_decks/general_connections.lvs (5LM).
module MetalStack
  TOP = 'grx930_test_chip'
  # metal layer pairs as in rule_decks/general_connections.lvs (5LM); drawn + dummy layers
  SRC = {
    'm1' => [[34, 0], [34, 4]], 'm2' => [[36, 0], [36, 4]], 'm3' => [[42, 0], [42, 4]],
    'm4' => [[46, 0], [46, 4]], 'm5' => [[81, 0], [81, 4]],
    'v1' => [[35, 0]], 'v2' => [[38, 0]], 'v3' => [[40, 0]], 'v4' => [[41, 0]]
  }
  # metal-via connect pairs
  EDGES = [%w[m1 v1], %w[v1 m2], %w[m2 v2], %w[v2 m3], %w[m3 v3], %w[v3 m4], %w[m4 v4],
           %w[v4 m5]]
  # walk/report order: m1 v1 m2 v2 m3 v3 m4 v4 m5
  ORDER = EDGES.flatten.uniq
  # boundary labels on 81/10 (top cell's own texts)
  LABEL_LAYER = [81, 10]
  LABEL_NAMES = %w[VDD VSS]

  # Read the GDS, get the top cell, print the READ line and return [layout, top cell].
  # with_dbu adds the dbu field to the READ line.
  def self.read_top(file, t0, with_dbu = false)
    ly = RBA::Layout.new
    ly.read(file)
    top = ly.cell(TOP)
    abort('no top cell') unless top
    extra = with_dbu ? " dbu=#{ly.dbu}" : ''
    puts format('READ %.1f s top=%s bbox=%s%s', Time.now - t0, top.name, top.bbox.to_s, extra)
    [ly, top]
  end

  # Flatten the top cell's shapes on the SRC layers into merged regions; print one line per
  # layer and return { name => region }.
  def self.load_regions(ly, top)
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
    regs
  end

  # Region of polygons in reg that touch the 2-dbu box at the label point pt.
  def self.seed_at(reg, pt)
    box = RBA::Region.new(RBA::Box.new(pt.x, pt.y, pt.x + 2, pt.y + 2))
    reg.interacting(box)
  end

  # Read the top cell's own 81/10 VDD/VSS texts, print each LABEL line, abort when one is
  # missing, and return { 'VDD' => pos, 'VSS' => pos }.
  def self.labels(ly, top)
    lab = {}
    li = ly.find_layer(*LABEL_LAYER)
    if li
      top.shapes(li).each do |s|
        next unless s.is_text
        str = s.text.string
        next unless LABEL_NAMES.include?(str)
        pos = s.text.trans.disp
        lab[str] = pos
        puts "LABEL #{str} at #{pos.x} #{pos.y}"
      end
    end
    abort('missing VDD/VSS label') unless lab['VDD'] && lab['VSS']
    lab
  end
end
