/*
 * Drawings to start from in the plan editor: a sloop from the side and from above, made
 * from a few measures. Simplified drawings of our own, not the builder's plans: the lengths
 * are published ones, the proportions between them (stem, transom, keel, coachroof, bulkheads)
 * were read off the X-362 Sport's sail plan and accommodation plan.
 *
 *   Plans.make('side' | 'top', boat, id) -> a plan of an editor document (see MDL.md, "plan")
 *   Plans.BOATS -> measures in metres of known boats; "estimated" names what is not published
 *
 * One plan unit is one centimetre on the boat. Used by the editor and by Node.
 */
(function (root, factory) {
  if (typeof module === 'object' && module.exports) module.exports = factory()
  else root.Plans = factory()
})(typeof self !== 'undefined' ? self : this, function () {
  'use strict'

  const BOATS = {
    x362: {
      name: 'X-Yachts X-362 Sport',
      length: 10.73, waterline: 9.27, beam: 3.48, draft: 2.05,
      freeboard: 1.17, mainP: 13.84, mainE: 4.69, foreI: 14.2, foreJ: 3.81, bulb: true,
      estimated: ['freeboard', 'coachroof', 'interior']   // read off published drawings, by eye
    },
    sloop: {
      name: 'Cruising sloop',
      length: 12, waterline: 10.8, beam: 3.9, draft: 2,
      freeboard: 1.3, mainP: 14.5, mainE: 5, foreI: 15.5, foreJ: 4.4,
      estimated: []
    }
  }

  const r = Math.round
  const line = pts => pts.map(p => `${r(p[0])},${r(p[1])}${p[2] ? '~' : ''}`).join(' ')
  const shape = (kind, attrs, text) => Object.assign({ kind, attrs }, text ? { text } : {})
  const light = (path, color) => ({ state: `electrical.switches.${path}.state`, oncolor: color })
  const WARM = '#ffe9a8'

  function side (B) {
    const L = B.length * 100
    const m = 60                                   // margin
    const top = 60
    const fb = B.freeboard * 100
    const D = B.draft * 100
    const X = f => m + f * L                       // 0 = the end of the transom, 1 = the stem at the deck
    const boomUp = 143                             // boom above the deck
    const deck = top + 15 + B.mainP * 100 + boomUp
    const wl = deck + fb
    const h = wl + D + 40
    const foot = 0.954                             // where the stem meets the water
    const stern = foot - B.waterline / B.length    // and where the hull leaves it
    const stay = X(0.963)
    const mastX = stay - B.foreJ * 100
    const s = []
    const poly = (pts, attrs) => s.push(shape('poly', Object.assign({ points: line(pts) }, attrs)))
    const wire = (pts, attrs) => s.push(shape('line', Object.assign({ points: line(pts) }, attrs)))
    // what is under water: fin keel, with its bulb when it has one, rudder, saildrive
    const root = wl + D * 0.2
    if (B.bulb) {
      poly([[X(0.47), root], [X(0.454), wl + D * 0.83], [X(0.392), wl + D * 0.87, 1], [X(0.368), wl + D * 0.97, 1], [X(0.375), wl + D], [X(0.49), wl + D], [X(0.508), wl + D * 0.96, 1], [X(0.526), wl + D * 0.87], [X(0.575), root]], { fill: 'dim' })
    } else poly([[X(0.46), root], [X(0.45), wl + D * 0.97, 1], [X(0.46), wl + D], [X(0.53), wl + D], [X(0.545), wl + D * 0.96, 1], [X(0.59), root]], { fill: 'dim' })
    poly([[X(0.04), wl - 8], [X(0.022), wl + D * 0.81], [X(0.036), wl + D * 0.81], [X(0.073), wl + D * 0.36, 1], [X(0.085), wl]], { fill: 'dim' })
    poly([[X(0.284), wl + 30], [X(0.284), wl + D * 0.31], [X(0.252), wl + D * 0.32], [X(0.252), wl + D * 0.36], [X(0.303), wl + D * 0.36], [X(0.303), wl + 30]], { fill: 'dim' })
    // hull: flat sheer, long straight stem, transom open to the water
    poly([[X(0.049), deck], [X(0.5), deck + 5, 1], [X(1), deck - 3], [X(foot), wl], [X(foot) - 7, wl + 9], [X(0.76), wl + D * 0.17, 1], [X(0.56), wl + D * 0.225, 1], [X(0.38), wl + D * 0.2, 1], [X(0.2), wl + D * 0.09, 1], [X(stern), wl], [X(0), wl - fb * 0.26], [X(0.018), wl - fb * 0.55, 1]], { fill: 'line', stroke: 'fg', width: '6' })
    wire([[X(0.012), wl - fb * 0.33], [X(0.965), wl - fb * 0.3]], { stroke: 'dim', width: '5' })
    wire([[X(stern), wl], [X(foot), wl]], { stroke: 'accent', width: '5' })
    // coachroof: low, long, down to the foredeck
    poly([[X(0.297), deck + 2], [X(0.309), deck - 48], [X(0.6), deck - 50, 1], [X(0.7), deck - 33, 1], [X(0.808), deck + 2]], { fill: 'panel', stroke: 'fg', width: '5' })
    for (const [a, b, sw] of [[0.337, 0.376, 'galley'], [0.392, 0.45, 'galley'], [0.494, 0.553, 'saloon'], [0.572, 0.634, 'saloon']]) {
      poly([[X(a), deck - 13], [X(a), deck - 35], [X(b), deck - 35], [X(b), deck - 13]], Object.assign({ fill: 'line' }, light(sw, WARM)))
    }
    // rails, then the rig: the light on the foredeck first, under the sails
    wire([[X(0.05), deck], [X(0.043), deck - 58], [X(1.012), deck - 60], [X(0.98), deck - 3]], { stroke: 'dim', width: '3' })
    const tack = [mastX - 8, deck - boomUp]
    const head = [mastX - 8, tack[1] - B.mainP * 100]
    const clew = [tack[0] - B.mainE * 100, tack[1] + 4]
    const hounds = deck - B.foreI * 100            // the forestay's end on the mast
    poly([[mastX, deck - 700], [X(0.98), deck - 4], [X(0.66), deck - 4]], light('deck', '#5a5330'))
    poly([tack, clew, [(clew[0] + head[0]) / 2 - 45, (clew[1] + head[1]) / 2, 1], [head[0] - 16, head[1]], head], { fill: 'line', stroke: 'dim', width: '4' })
    poly([[stay - 8, deck - 22], [mastX + 12, deck - 64], [mastX + 9, hounds + 40]], { fill: 'line', stroke: 'dim', width: '4' })
    wire([[X(0.06), deck], [mastX - 30, head[1] - 12]], { stroke: 'dim', width: '3' })
    wire([[stay, deck], [mastX, hounds]], { stroke: 'dim', width: '3' })
    for (const up of [0.35, 0.67]) wire([[mastX, deck - up * B.mainP * 112], [mastX - 48, deck - up * B.mainP * 112 - 8]], { stroke: 'dim', width: '4' })
    wire([[mastX, deck - 48], [mastX, head[1] - 14]], { stroke: 'fg', width: '14' })
    wire([[mastX, tack[1] + 8], [clew[0] - 12, clew[1] + 8]], { stroke: 'fg', width: '10' })
    // lights
    const lamp = (x, y, rad, fill, l) => s.push(shape('circle', Object.assign({ at: `${r(x)},${r(y)}`, r: String(rad), fill }, l)))
    lamp(mastX, head[1] - 36, 20, 'line', light('anchor', '#ffffff'))
    lamp(mastX + 14, deck - 760, 16, 'dim', light('steaming', '#ffffff'))
    lamp(X(1) + 4, deck - 48, 18, 'line', light('navigation', '#30d158'))
    lamp(X(0.045), deck - 48, 18, 'line', light('navigation', '#ffffff'))
    poly([[X(0.01), wl + 14], [X(0) - 50, wl + 60], [X(0) + 110, wl + 115]], light('underwater', '#2f7fd0'))
    return { w: r(L + 2 * m), h: r(h), shapes: s }
  }

  // half of the hull seen from above: how far along from the transom, how wide (1 = half the beam)
  const HALF = [[0, 0.22], [0.007, 0.42], [0.025, 0.62], [0.06, 0.79], [0.115, 0.88], [0.226, 0.96], [0.374, 1], [0.49, 0.955], [0.68, 0.73], [0.8, 0.49], [0.895, 0.265], [1, 0.03]]
  const half = f => {
    const i = Math.max(1, HALF.findIndex(p => p[0] >= f))
    const [a, b] = [HALF[i - 1], HALF[i]]
    return a[1] + (b[1] - a[1]) * (f - a[0]) / (b[0] - a[0])
  }

  function top (B) {
    const L = B.length * 100
    const b = B.beam * 100
    const m = 40
    const cy = b / 2 + m
    const X = f => m + f * L
    const Y = f => cy + f * b / 2                  // -1 port (up), 1 starboard; the bow is on the right
    const s = []
    const edge = (f, sideOf, round) => [X(f), Y(sideOf * (half(f) - 0.07)), round]    // inside the hull
    const room = (sw, pts) => s.push(shape('poly', Object.assign({ points: line(pts), fill: 'panel', stroke: 'dim', width: '3' }, light(sw, WARM))))
    const curve = HALF.slice(0, -1)
    s.push(shape('poly', { points: line([[X(1), Y(-0.03)], ...curve.slice().reverse().map(p => [X(p[0]), Y(-p[1]), 1]), ...curve.map(p => [X(p[0]), Y(p[1]), 1]), [X(1), Y(0.03)]]), fill: 'bg', stroke: 'fg', width: '7' }))
    // cabins between the bulkheads: aft port and starboard with the cockpit between, head, galley, saloon, forecabin
    for (const [sw, d] of [['aftPort', -1], ['aftStarboard', 1]]) room(sw, [edge(0.115, d), edge(0.23, d, 1), edge(0.375, d), [X(0.375), Y(d * 0.27)], [X(0.115), Y(d * 0.27)]])
    room('head', [edge(0.385, -1), edge(0.495, -1), [X(0.495), Y(-0.34)], [X(0.385), Y(-0.34)]])
    room('galley', [edge(0.385, 1), edge(0.505, 1), [X(0.505), Y(0.34)], [X(0.385), Y(0.34)]])
    room('saloon', [edge(0.505, -1), edge(0.6, -1, 1), edge(0.675, -1), edge(0.675, 1), edge(0.6, 1, 1), edge(0.515, 1), [X(0.515), Y(0.28)], [X(0.385), Y(0.28)], [X(0.385), Y(-0.28)], [X(0.505), Y(-0.28)]])
    room('forecabin', [edge(0.685, -1), edge(0.8, -1, 1), edge(0.885, -1), edge(0.885, 1), edge(0.8, 1, 1), edge(0.685, 1)])
    // furniture: table, settees, berths, wash basin, stove and sink, steps, mast; transom and swim ladder
    const thin = { stroke: 'dim', width: '3' }
    const box = (x0, y0, x1, y1) => s.push(shape('poly', Object.assign({ points: line([[X(x0), Y(y0)], [X(x1), Y(y0)], [X(x1), Y(y1)], [X(x0), Y(y1)]]) }, thin)))
    const wire = pts => s.push(shape('line', Object.assign({ points: line(pts) }, thin)))
    box(0.53, -0.2, 0.62, 0.2)
    wire([[X(0.515), Y(-0.44)], [X(0.672), Y(-0.36)]])
    wire([[X(0.515), Y(0.44)], [X(0.672), Y(0.36)]])
    wire([[X(0.73), Y(-0.55)], [X(0.73), Y(0.55)]])
    wire([[X(0.73), Y(0)], [X(0.88), Y(0)]])
    wire([[X(0.895), Y(-0.2)], [X(0.895), Y(0.2)]])
    wire([[X(0.3), Y(-0.75)], [X(0.3), Y(-0.29)]])
    wire([[X(0.3), Y(0.75)], [X(0.3), Y(0.29)]])
    s.push(shape('circle', Object.assign({ at: `${r(X(0.42))},${r(Y(-0.68))}`, r: '18,24' }, thin)))
    s.push(shape('rect', Object.assign({ at: `${r(X(0.4))},${r(Y(0.62))}`, size: '40,34' }, thin)))
    s.push(shape('circle', Object.assign({ at: `${r(X(0.475))},${r(Y(0.5))}`, r: '15' }, thin)))
    wire([[X(0.06), Y(-0.73)], [X(0.046), Y(0), 1], [X(0.06), Y(0.73)]])
    box(0.014, -0.2, 0.033, 0.2)
    s.push(shape('poly', Object.assign({ points: line([[X(0.075), Y(-0.21)], [X(0.31), Y(-0.21)], [X(0.31), Y(0.21)], [X(0.075), Y(0.21)]]), fill: 'line' }, light('cockpit', '#c9b06a'))))
    for (const f of [0.33, 0.35, 0.37]) wire([[X(f), Y(-0.18)], [X(f), Y(0.18)]])
    s.push(shape('circle', { at: `${r(X(0.963) - B.foreJ * 100)},${r(cy)}`, r: '8,11', fill: 'fg' }))
    // navigation lights
    const lamp = (f, y, c) => s.push(shape('circle', Object.assign({ at: `${r(X(f))},${r(Y(y))}`, r: '14', fill: 'line' }, light('navigation', c))))
    lamp(0.962, -0.2, '#ff3b30')
    lamp(0.962, 0.2, '#30d158')
    lamp(0.04, 0.42, '#ffffff')
    return { w: r(L + 2 * m), h: r(b + 2 * m), shapes: s }
  }

  function make (view, boat, id) {
    const B = Object.assign({}, BOATS.sloop, boat || {})
    const p = view === 'top' ? top(B) : side(B)
    return { id: id || view, title: `${B.name || 'Boat'}, ${view}`, attrs: { view, w: String(p.w), h: String(p.h) }, shapes: p.shapes }
  }

  return { BOATS, make }
})
