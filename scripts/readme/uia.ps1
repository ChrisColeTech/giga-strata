# Drives the app through UI Automation (no mouse or keyboard) for the README GIF (docs/README-MEDIA.md).
# uia.ps1 -ProcId <pid> -Dump                          every named control and its screen rectangle
# uia.ps1 -ProcId <pid> -Name <name> [-Type <ControlType>] [-Index n] [-Rect]
#         [-Action invoke|select|toggle|expand|focus|value] [-Value v]
# -Index picks among controls with the same name (e.g. each row's Serve); -Rect prints the rectangle only.
param([int]$ProcId, [switch]$Dump, [string]$Name, [string]$Type, [string]$Action = "invoke", [string]$Value, [int]$Index = 0, [switch]$Rect)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$A = [System.Windows.Automation.AutomationElement]
$cond = New-Object System.Windows.Automation.PropertyCondition($A::ProcessIdProperty, $ProcId)
$tops = $A::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $cond)
if ($Dump) {
    foreach ($t in $tops) {
        "== TOP '$($t.Current.Name)' $($t.Current.BoundingRectangle)"
        $all = $t.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
        foreach ($e in $all) {
            $c = $e.Current
            if ($c.Name -or $c.ControlType.ProgrammaticName -match 'Button|Edit|Tab|List|Combo|Menu|Check|Slider|Spin') {
                "{0,-28} '{1}' {2}" -f $c.ControlType.ProgrammaticName, $c.Name, $c.BoundingRectangle
            }
        }
    }
    exit 0
}
$hits = @()
foreach ($t in $tops) {
    $all = $t.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
    foreach ($e in $all) {
        if ($e.Current.Name -eq $Name -and (-not $Type -or $e.Current.ControlType.ProgrammaticName -eq "ControlType.$Type")) { $hits += $e }
    }
}
if ($hits.Count -le $Index) { "NOTFOUND $Name"; exit 1 }
$e = $hits[$Index]
if ($Rect) { "$($e.Current.BoundingRectangle)"; exit 0 }
switch ($Action) {
    "invoke" { $e.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
    "select" { $e.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select() }
    "toggle" { $e.GetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern).Toggle() }
    "expand" { $e.GetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern).Expand() }
    "focus"  { $e.SetFocus() }
    "value"  { $e.GetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern).SetValue($Value) }
}
"OK $Action '$Name' $($e.Current.BoundingRectangle)"
