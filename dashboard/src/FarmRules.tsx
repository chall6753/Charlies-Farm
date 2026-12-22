import FarmWorkspace from './FarmWorkspace'

import RuleEditor from './RuleEditor'
import './operator-controls.css'

const sections = [
  { title: 'Nutrients and pH', rules: [
    ['Nutrients A + B', 'Below the nutrient threshold, dose 1 mL of A and 1 mL of B. Wait five minutes after completion and check fresh readings.'],
    ['pH Down', 'At or above the pH Down threshold, dose 1 mL. If EC also calls for nutrients, dose nutrients first. After five minutes of mixing, use fresh readings to decide whether another dose is due.'],
    ['After mixing', 'Unchanged EC or pH can still call for another correction. Use the current thresholds at each check.'],
    ['Low pH', 'At or below the low pH threshold, hold dosing for operator attention.'],
  ] },
  { title: 'Outlets', rules: [
    ['1 · Water heater', 'Turn on at the lower threshold and off at the upper threshold, or if the water temperature reading becomes unavailable.'],
    ['2 · Grow light', 'Follow the configured Mountain time window, including windows crossing midnight. An invalid clock commands the light off. The normally closed contact can supply power if relay power is lost or during reset.'],
    ['3 · Reserved empty', 'The controller excludes outlet 3 from automatic commands.'],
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
    <section className="operator-reference" aria-labelledby="rules-reference-title">
      <h2 id="rules-reference-title">How the rules work</h2>
      {sections.map(section =>
      <details key={section.title}>
        <summary>{section.title}</summary>
        <dl>{section.rules.map(([label, rule]) => <div key={label}><dt>{label}</dt><dd>{rule}</dd></div>)}</dl>
      </details>
    )}</section>
  </FarmWorkspace>
}
