# Makes D:\ArelaInstaller\package: the same content as the portable, with the rules of D:\Arela\tools\release\release.py
# (OUT, ground() and the texts). Hard links: the package itself is not changed, and the dates are the same.
param([string]$Package='D:\Arela\build\package\Windows',[string]$To='D:\ArelaInstaller\package')
$ErrorActionPreference='Stop'; $repo='D:\Arela'; $public='https://github.com/dvilelaf/arela'
$py=Get-Content "$repo\tools\release\release.py" -Raw
if($py -notmatch 'OUT = re\.compile\(\s*r"([^"]+)"'){throw 'OUT not found in release.py'}; $out=[regex]$Matches[1]
if($py -notmatch 'coast_16m' -or $py -notmatch 'strip/tiles/heights\.f32'){throw 'ground() of release.py has changed: look at it'}
if(Test-Path $To){Remove-Item $To -Recurse -Force}; $gone=0
foreach($f in Get-ChildItem $Package -Recurse -File){ $n=$f.FullName.Substring($Package.Length).Replace('\','/'); if($out.IsMatch($n)){$gone+=$f.Length;continue}
  $q=$To+$f.FullName.Substring($Package.Length); $null=New-Item -ItemType Directory -Force (Split-Path $q); $null=New-Item -ItemType HardLink -Path $q -Value $f.FullName }
"left out by OUT: $([int]($gone/1MB)) MB"
$d="$To\Arela\Content\Derived"; $unread=@("$d\strip\tiles\heights.f32"); $pairs=@(,@("$d\strip\tiles\footing.u16","$d\strip\tiles\heights.f32")); $moves=@()
$unread+=@(Get-ChildItem $d -Filter '*_coastdist.*' | ? {$_.Name -notlike 'coast_16m*'} | % FullName)
foreach($f in Get-ChildItem $d -Filter '*_footing.f32'){ $name=$f.FullName -replace '_footing\.f32$',''; $pairs+=,@($f.FullName,"${name}_detail.f32"); $moves+=,@($f.FullName,"$name.f32"); $unread+="${name}_detail.f32","${name}_detail.json","${name}_footing.json" }
foreach($p in $pairs){ if((Get-Item $p[0]).LastWriteTimeUtc -lt (Get-Item $p[1]).LastWriteTimeUtc){throw "$($p[0]) is older than $($p[1])"} }
$size=0; foreach($u in $unread){ $size+=(Get-Item $u).Length; [IO.File]::Delete($u) }; "not read by the game: $($unread.Count) files, $([int]($size/1MB)) MB"
foreach($m in $moves){ [IO.File]::Delete($m[1]); [IO.File]::Move($m[0],$m[1]) }
foreach($t in 'README.md','README.gl.md','README.es.md','CHANGELOG.md','LICENSE','LICENSE-ASSETS.md','NOTICES.md'){ # as inside() of release.py
  $s=[IO.File]::ReadAllText("$repo\$t") -replace '(?m)^(<!--|\[?!\[|https://github\.com/user-attachments).*\n',''
  $s=$s.Replace('](../../releases)',"]($public/releases)").Replace('](docs/',"]($public/blob/main/docs/")
  [IO.File]::WriteAllText("$To\$t",($s -replace '\n{3,}',"`n`n").TrimStart("`n")) }
Copy-Item "$repo\licenses" "$To\licenses" -Recurse; Copy-Item "$repo\unreal\Arela\Content\Fonts\OFL.txt" "$To\licenses\OFL-1.1-font.txt"
$a=Get-ChildItem $To -Recurse -File; "$($a.Count) files, $([math]::Round(($a|measure Length -Sum).Sum/1GB,2)) GB in $To"
