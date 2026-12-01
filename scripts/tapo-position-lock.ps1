# Keep operator moves and the daily frame capture from overlapping.
function Invoke-WithTapoPositionLock([scriptblock]$Action) {
    $mutex = [Threading.Mutex]::new($false, 'Local\CharliesFarmTapoPosition')
    $held = $false
    try {
        try { $held = $mutex.WaitOne(1500) }
        catch [Threading.AbandonedMutexException] { $held = $true }
        if (!$held) { throw 'Camera position is in use.' }
        & $Action
    } finally {
        if ($held) { $mutex.ReleaseMutex() }
        $mutex.Dispose()
    }
}
