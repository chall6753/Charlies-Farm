import FarmWorkspace from './FarmWorkspace'

import RuleEditor from './RuleEditor'

const sections = [
  { title: 'Nutrients and pH', rules: [
    ['Nutrients A + B', 'Below the nutrient threshold, dose 1 mL of A and 1 mL of B. Wait five minutes after completion and check fresh readings.'],
    ['pH Down', 'At or above the pH Down threshold, dose 1 mL. If EC also calls for nutrients, dose nutrients first. After five minutes of mixing, use fresh readings to decide whether another dose is due.'],
    ['After mixing', 'Unchanged EC or pH can still call for another correction. Use the current thresholds at each check.'],
    ['Low pH', 'At or below the low pH threshold, hold dosing for operator attention.'],
  ] },
  { title: 'Outlets', rules: [
    ['1 · Water heater', 'Turn on at the lower threshold and off at the upper threshold, or if the water temperature reading becomes unavailable.'],
    ['2 · Outside automatic control', 'The controller excludes outlet 2 from automatic commands. Its normally closed contact can supply power during a reset.'],
    ['3 · Grow light', 'Follow the configured Mountain time window, including windows that cross midnight. An invalid clock keeps the light off.'],
    ['4 · Fan', 'Turn on when either high threshold is reached. Each request clears at its lower threshold. The fan stops when both clear.'],
  ] },
  { title: 'Pauses and recovery', rules: [
    ['Waiting for EC', 'Hold new doses while EC is unavailable. Continue checking pumps already commanded.'],
    ['Review required', 'Unconfirmed delivery or an incomplete nutrient pair locks dosing for operator review.'],
    ['Circulation', 'Before arming, confirm water is circulating, probes are submerged and tubing is in place. The system has no flow or reservoir-level switch.'],
    ['Restart or lost link to the Uno', 'Outlet automation and dosing disarm. A Wi-Fi outage alone allows an already running local session to continue.'],
  ] },
]

export default function FarmRules() {
  return <FarmWorkspace view="rules" title="System rules" description="Operating thresholds for the NFT lettuce system.">
    <RuleEditor />
    <div className="farm-rules">{sections.map(section =>
      <section className="panel" key={section.title}>
        <div className="panel-heading"><h2>{section.title}</h2></div>
        <dl>{section.rules.map(([label, rule]) => <div key={label}><dt>{label}</dt><dd>{rule}</dd></div>)}</dl>
      </section>
    )}</div>
  </FarmWorkspace>
}
