// A pretend autopilot for the tests (test servers only): it registers with the server's
// autopilot API as a real one does, steers nothing, and sends its state once a second.
// It tacks only in wind mode, so a tack in auto mode shows a refusal on the display.
module.exports = app => {
  const D = Math.PI / 180
  const states = [{ name: 'standby', engaged: false }, { name: 'auto', engaged: true }, { name: 'wind', engaged: true }, { name: 'route', engaged: true }]
  let state = 'standby'
  let target = null
  let timer = null
  // the sample data's source sends null: take the number of any other source
  const now = p => {
    const n = app.getSelfPath(p) || {}
    return [n, ...Object.values(n.values || {})].map(x => x.value).find(v => typeof v === 'number') || 0
  }
  const engaged = () => state !== 'standby'
  const send = () => {
    app.autopilotUpdate('fake', { state, engaged: engaged(), target })
    if (target === null) return
    app.handleMessage('fake-pilot', { updates: [{ values: [{ path: 'steering.autopilot.target.' + (state === 'wind' ? 'windAngleApparent' : 'headingMagnetic'), value: target }] }] })
  }
  const setState = async s => {
    if (!states.some(x => x.name === s)) throw new Error(`No mode ${s}`)
    state = s
    target = s === 'standby' ? null : s === 'wind' ? now('environment.wind.angleApparent') : now('navigation.headingMagnetic')
    send()
  }
  const no = async () => { throw new Error('Not implemented') }
  return {
    id: 'displaysk-fake-pilot',
    name: 'DisplaySK fake autopilot (tests)',
    schema: { type: 'object', properties: {} },
    start () {
      app.registerAutopilotProvider({
        getData: async () => ({ options: { states, modes: [], actions: [] }, state, mode: null, engaged: engaged(), target }),
        getState: async () => state,
        setState,
        getMode: no,
        setMode: no,
        getTarget: async () => target,
        setTarget: async v => { target = v; send() },
        adjustTarget: async v => { if (!engaged()) throw new Error('In standby'); target += v; send() },
        engage: () => setState('auto'),
        disengage: () => setState('standby'),
        tack: async dir => { if (state !== 'wind') throw new Error('Tack works in wind mode only'); target = -target; send() },
        gybe: no,
        dodge: no,
        courseCurrentPoint: no,
        courseNextPoint: no
      }, ['fake'])
      timer = setInterval(send, 1000)
      send()
    },
    stop () { clearInterval(timer) }
  }
}
