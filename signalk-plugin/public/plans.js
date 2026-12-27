/*
 * Drawings to start from in the plan editor: a sloop from the side and from above, made
 * from a few measures. Simplified drawings of our own, not the builder's plans.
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
      length: 10.7, waterline: 9.27, beam: 3.48, draft: 2.05,
      freeboard: 1.05, mainP: 13.6, mainE: 4.75, foreI: 14.5, foreJ: 4.1,
      estimated: ['freeboard', 'mainP', 'mainE', 'foreI', 'foreJ', 'interior']
    },
    sloop: {
      name: 'Cruising sloop',
      length: 12, waterline: 10.8, beam: 3.9, draft: 2,
      freeboard: 1.25, mainP: 14.5, mainE: 5, foreI: 15.5, foreJ: 4.4,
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
    const X = f => m + f * L                       // 0 = transom, 1 = stem
    const mastX = X(1) - 15 - B.foreJ * 100
    const boomUp = 130                             // boom above the deck
    const deck = top + B.mainP * 100 + boomUp
    const wl = deck + fb
    const h = wl + B.draft * 100 + 40
    const over = (L - B.waterline * 100) / 2       // overhang at each end
    const D = B.draft * 100
    const head = [mastX - 8, top]
    const tack = [mastX - 8, deck - boomUp]
    const clew = [mastX - 8 - B.mainE * 100, deck - boomUp + 12]
    const s = []
    // keel, rudder and hull
    s.push(shape('poly', { points: line([[X(0.62), wl + D * 0.2], [X(0.5), wl + D * 0.2], [X(0.475), wl + D * 0.88], [X(0.565), wl + D * 0.88]]), fill: 'dim' }))
    s.push(shape('poly', { points: line([[X(0.42), wl + D * 0.93, 1], [X(0.46), wl + D * 0.86, 1], [X(0.56), wl + D * 0.85, 1], [X(0.62), wl + D * 0.92, 1], [X(0.56), wl + D, 1], [X(0.46), wl + D, 1]]), fill: 'dim' }))
    s.push(shape('poly', { points: line([[X(0.17), wl + 12], [X(0.1), wl + 6], [X(0.105), wl + D * 0.76], [X(0.145), wl + D * 0.76]]), fill: 'dim' }))
    s.push(shape('poly', { points: line([[X(0), deck + 6], [X(0.5), deck + 14, 1], [X(1), deck - 8], [X(1) - over * 0.85, wl], [X(0.72), wl + D * 0.19, 1], [X(0.45), wl + D * 0.225, 1], [X(0.2), wl + D * 0.12, 1], [X(0) + over * 0.8, wl - 8], [X(0) + 22, wl - fb * 0.45]]), fill: 'line', stroke: 'fg', width: '6' }))
    s.push(shape('line', { points: line([[X(0) + over * 0.8, wl], [X(1) - over * 0.8, wl]]), stroke: 'accent', width: '5' }))
    s.push(shape('poly', { points: line([[X(0.31), deck + 8], [X(0.335), deck - 34], [X(0.55), deck - 40, 1], [X(0.72), deck - 14, 1], [X(0.76), deck + 2]]), fill: 'panel', stroke: 'fg', width: '5' }))
    for (const [a, b, sw] of [[0.36, 0.43, 'galley'], [0.46, 0.53, 'saloon'], [0.56, 0.63, 'saloon']]) {
      s.push(shape('poly', Object.assign({ points: line([[X(a), deck - 10], [X(a), deck - 28], [X(b), deck - 28], [X(b), deck - 10]]), fill: 'line' }, light(sw, WARM))))
    }
    // rig: the light cones first, under the sails
    s.push(shape('poly', Object.assign({ points: line([[mastX, deck - 700], [X(0.98), deck - 4], [X(0.66), deck - 4]]) }, light('deck', '#5a5330'))))
    s.push(shape('poly', { points: line([tack, clew, [(clew[0] + head[0]) / 2 - B.mainE * 30, (clew[1] + head[1]) / 2, 1], head]), fill: 'line', stroke: 'dim', width: '4' }))
    const jibHead = [mastX + 8, Math.max(top + 25, deck - 8 - B.foreI * 100)]
    s.push(shape('poly', { points: line([[X(1) - 18, deck - 14], [mastX + 6, deck - 60], [mastX + 30, (jibHead[1] + deck) / 2, 1], jibHead]), fill: 'line', stroke: 'dim', width: '4' }))
    s.push(shape('line', { points: line([[X(0.012), deck + 6], [mastX, top - 12]]), stroke: 'dim', width: '3' }))
    s.push(shape('line', { points: line([[mastX, deck - 20], [mastX, top - 14]]), stroke: 'fg', width: '14' }))
    s.push(shape('line', { points: line([[mastX, tack[1] + 6], [clew[0] - 12, clew[1] + 6]]), stroke: 'fg', width: '10' }))
    // lights
    s.push(shape('circle', Object.assign({ at: `${r(mastX)},${r(top - 30)}`, r: '20', fill: 'line' }, light('anchor', '#ffffff'))))
    s.push(shape('circle', Object.assign({ at: `${r(mastX + 14)},${r(deck - 760)}`, r: '16', fill: 'dim' }, light('steaming', '#ffffff'))))
    s.push(shape('circle', Object.assign({ at: `${r(X(1) - 14)},${r(deck - 36)}`, r: '18', fill: 'line' }, light('navigation', '#30d158'))))
    s.push(shape('circle', Object.assign({ at: `${r(X(0) + 10)},${r(deck - 24)}`, r: '18', fill: 'line' }, light('navigation', '#ffffff'))))
    s.push(shape('poly', Object.assign({ points: line([[X(0) + over * 0.7, wl + 14], [X(0) - 40, wl + 60], [X(0) + over + 40, wl + 110]]) }, light('underwater', '#2f7fd0'))))
    return { w: r(L + 2 * m), h: r(h), shapes: s }
  }

  function top (B) {
    const L = B.length * 100
    const b = B.beam * 100
    const m = 40
    const cy = b / 2 + m
    const X = f => m + f * L
    const Y = f => cy + f * b / 2                  // -1 port (up), 1 starboard; the bow is on the right
    const s = []
    const room = (sw, pts) => s.push(shape('poly', Object.assign({ points: line(pts), fill: 'panel', stroke: 'dim', width: '3' }, light(sw, WARM))))
    s.push(shape('poly', { points: line([[X(1), Y(0)], [X(0.85), Y(-0.5), 1], [X(0.65), Y(-0.9), 1], [X(0.42), Y(-1), 1], [X(0.2), Y(-0.92), 1], [X(0), Y(-0.68)], [X(0), Y(0.68)], [X(0.2), Y(0.92), 1], [X(0.42), Y(1), 1], [X(0.65), Y(0.9), 1], [X(0.85), Y(0.5), 1]]), fill: 'bg', stroke: 'fg', width: '7' }))
    // cabins: aft port and starboard with the companionway between, head, galley, saloon, forecabin
    room('aftPort', [[X(0.1), Y(-0.72)], [X(0.2), Y(-0.84), 1], [X(0.34), Y(-0.9)], [X(0.34), Y(-0.2)], [X(0.1), Y(-0.2)]])
    room('aftStarboard', [[X(0.1), Y(0.72)], [X(0.2), Y(0.84), 1], [X(0.34), Y(0.9)], [X(0.34), Y(0.2)], [X(0.1), Y(0.2)]])
    room('head', [[X(0.35), Y(-0.9)], [X(0.46), Y(-0.92)], [X(0.46), Y(-0.3)], [X(0.35), Y(-0.3)]])
    room('galley', [[X(0.35), Y(0.9)], [X(0.48), Y(0.92)], [X(0.48), Y(0.3)], [X(0.35), Y(0.3)]])
    room('saloon', [[X(0.47), Y(-0.92)], [X(0.6), Y(-0.87), 1], [X(0.7), Y(-0.74)], [X(0.7), Y(0.74)], [X(0.6), Y(0.87), 1], [X(0.49), Y(0.92)], [X(0.49), Y(0.28)], [X(0.35), Y(0.28)], [X(0.35), Y(-0.28)], [X(0.47), Y(-0.28)]])
    room('forecabin', [[X(0.71), Y(-0.72)], [X(0.84), Y(-0.44), 1], [X(0.93), Y(-0.15)], [X(0.93), Y(0.15)], [X(0.84), Y(0.44), 1], [X(0.71), Y(0.72)]])
    // furniture
    const thin = { stroke: 'dim', width: '3' }
    s.push(shape('poly', Object.assign({ points: line([[X(0.52), Y(-0.16)], [X(0.66), Y(-0.16)], [X(0.66), Y(0.16)], [X(0.52), Y(0.16)]]) }, thin)))
    s.push(shape('line', Object.assign({ points: line([[X(0.5), Y(-0.5)], [X(0.69), Y(-0.45)]]) }, thin)))
    s.push(shape('line', Object.assign({ points: line([[X(0.5), Y(0.5)], [X(0.69), Y(0.45)]]) }, thin)))
    s.push(shape('line', Object.assign({ points: line([[X(0.76), Y(-0.5)], [X(0.76), Y(0.5)]]) }, thin)))
    s.push(shape('line', Object.assign({ points: line([[X(0.76), Y(0)], [X(0.92), Y(0)]]) }, thin)))
    s.push(shape('circle', Object.assign({ at: `${r(X(0.405))},${r(Y(-0.66))}`, r: '18,24' }, thin)))
    s.push(shape('rect', Object.assign({ at: `${r(X(0.375))},${r(Y(0.6))}`, size: '34,34' }, thin)))
    s.push(shape('rect', Object.assign({ at: `${r(X(0.425))},${r(Y(0.6))}`, size: '34,34' }, thin)))
    s.push(shape('poly', Object.assign({ points: line([[X(0.1), Y(-0.16)], [X(0.34), Y(-0.16)], [X(0.34), Y(0.16)], [X(0.1), Y(0.16)]]), fill: 'line' }, light('cockpit', '#c9b06a'))))
    // navigation lights
    s.push(shape('circle', Object.assign({ at: `${r(X(0.975))},${r(Y(-0.17))}`, r: '14', fill: 'line' }, light('navigation', '#ff3b30'))))
    s.push(shape('circle', Object.assign({ at: `${r(X(0.975))},${r(Y(0.17))}`, r: '14', fill: 'line' }, light('navigation', '#30d158'))))
    s.push(shape('circle', Object.assign({ at: `${r(X(0.015))},${r(Y(0))}`, r: '14', fill: 'line' }, light('navigation', '#ffffff'))))
    return { w: r(L + 2 * m), h: r(b + 2 * m), shapes: s }
  }

  function make (view, boat, id) {
    const B = Object.assign({}, BOATS.sloop, boat || {})
    const p = view === 'top' ? top(B) : side(B)
    return { id: id || view, title: `${B.name || 'Boat'}, ${view}`, attrs: { view, w: String(p.w), h: String(p.h) }, shapes: p.shapes }
  }

  return { BOATS, make }
})
