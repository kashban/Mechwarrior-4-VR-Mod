# The Release workflow's gate on the mutation tests (mutation.yml, every night): stops with an error
# - while the last run on the main branch failed, or
# - while one of the files the mutation tests work on was changed between that run's commit and the one released
#   (the night's run has not seen it yet: start the run by hand, then run the release again).
#   powershell -File tools\ci\mutation_gate.ps1 -Repo <owner/name> -Branch main -Commit <sha> -Files <path> ...
# Needs gh, signed in (in a workflow: GH_TOKEN, with "actions: read").
param(
    [Parameter(Mandatory = $true)][string]$Repo,
    [Parameter(Mandatory = $true)][string]$Branch,
    [Parameter(Mandatory = $true)][string]$Commit,
    [Parameter(Mandatory = $true)][string[]]$Files
)
$ErrorActionPreference = 'Stop'

$text = gh run list --repo $Repo --workflow mutation.yml --branch $Branch --status completed --limit 20 --json 'conclusion,url,headSha,createdAt'
if ($LASTEXITCODE -ne 0) { throw 'the runs of the mutation tests could not be read' }
# (a run that was cancelled says nothing: the newest one that ended by itself counts)
$runs = $text | ConvertFrom-Json # (in a variable first: Windows PowerShell hands the list on as one thing otherwise)
$last = @($runs | Where-Object { $_.conclusion -in 'success', 'failure', 'timed_out' }) | Select-Object -First 1
if (-not $last) { throw "no run of the mutation tests on $Branch found" }
"the last mutation run on ${Branch}: $($last.conclusion), $($last.createdAt), commit $($last.headSha.Substring(0, 7)) - $($last.url)"
if ($last.conclusion -ne 'success') {
    throw "The mutation tests failed in their last run on $Branch. Mend the tests (python tests/mutate.py), let the run pass, then run this release again."
}
if ($last.headSha -eq $Commit) { 'that run was on the commit released.'; exit 0 }

$changed = gh api "repos/$Repo/compare/$($last.headSha)...$Commit" --jq '.files[].filename'
if ($LASTEXITCODE -ne 0) { throw "what changed since $($last.headSha) could not be read" }
$touched = @($changed | Where-Object { $Files -contains $_ })
if ($touched.Count) {
    throw "Changed since the last mutation run: $($touched -join ', '). Start the run (gh workflow run mutation.yml), let it pass, then run this release again."
}
"nothing the mutation tests work on was changed since ($(@($changed).Count) other files)."
