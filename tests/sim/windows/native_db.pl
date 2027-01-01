# native_db.inc for the simulator, made from the SDK's own natives.h (ViceHook's data file isn't in Kerosene's repository):
# every native's id, name, how many 64-bit cells its arguments take (an Entity / Ped / Vehicle / Object / Vector3 is two,
# anything else one, as nativecaller.h pushes them) and its confidence, the comment above it. Where natives.h has two names
# for one id (VI_... and _0x...), the one the tests use (the remaining arguments: their source files), else the first.
use strict; use warnings;
my ($in, $out, @tests) = @ARGV; my ($conf, @ids, %row, %used) = ('?');
for my $t (@tests) { open my $f, '<:raw', $t or die $t; while (<$f>) { $used{$1} = 1 while /"([A-Za-z_][A-Za-z_0-9]+)"/g; } }
open my $f, '<:raw', $in or die $in;
while (<$f>) {
    s/\r?\n$//;
    if (m{^\s*//\s*(\S+)\s*$}) { $conf = $1; next; }
    next unless m{^\s*static inline .*?\b([A-Za-z_0-9]+)\(([^)]*)\)\s*\{\s*(?:return\s+)?vh::invoke<[^>]*>\((0x[0-9A-Fa-f]+)ull};
    my ($name, $args, $id) = ($1, $2, uc substr($3, 2));
    my $cells = 0;
    for my $a (split /,/, $args) { next unless $a =~ /\S/; $cells += $a =~ /^\s*(?:const\s+)?(Entity|Ped|Vehicle|Object|Vector3)\s*&?\s*\w+\s*$/ ? 2 : 1; }
    push @ids, $id unless $row{$id};
    next if $row{$id} && !($used{$name} && !$used{$row{$id}[0]});
    $row{$id} = [$name, $cells, $conf];
}
open my $o, '>:raw', $out or die $out;
print $o "struct NDB{unsigned long long id; const char* name; int args; const char* conf;};\nstatic const NDB kNDB[]={\n";
printf $o "{0x%sull,\"%s\",%d,\"%s\"},\n", $_, @{$row{$_}} for @ids;
print $o "};\n";
print scalar(@ids), " natives\n";
