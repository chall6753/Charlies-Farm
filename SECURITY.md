# Security reporting and boundaries

Do not post credentials, private camera images, or exploit details in public issues.
Use the repository's **Security > Report a vulnerability** option if available.
If private reporting is unavailable, open an issue requesting a private contact
without disclosing the vulnerability itself.

The current development branch is the only maintained software baseline. There
is no supported production release or response-time guarantee yet.

Keep device tokens, camera credentials, gateway keys, tunnel tokens, and local
configuration outside Git. Example configuration contains placeholders. CI uses
simulated devices and fixture credentials only. CI must never upload firmware,
connect to farm equipment, or deploy hosting resources.

The public spectator service publishes a limited projection. Operator access is
a separate authenticated service. Changes crossing that boundary require tests
for unauthorized access as well as successful requests. Physical actuation,
watchdogs, and power-loss behavior require separate commissioning evidence;
software tests cannot establish physical safety.

If a real credential is found in Git history, revoke or rotate it first. Removing
the current file alone does not remove earlier copies. Coordinate any history
rewrite with the maintainer before publishing affected commits.
