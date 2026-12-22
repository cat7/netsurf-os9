#!/usr/bin/perl
# Write a C file holding the given files as byte arrays.
# Usage: res-inline.pl out.c path:name ...
use strict;
my $out = shift;
open(my $o, '>', $out) or die "$out: $!";
print $o "/* generated */\n#include <stddef.h>\n#include <stdint.h>\n";
my @names;
my $i = 0;
for my $arg (@ARGV) {
	my ($path, $name) = split(/:/, $arg, 2);
	open(my $f, '<:raw', $path) or die "$path: $!";
	local $/; my $d = <$f>; close $f;
	print $o "static const uint8_t res_$i\[\] = {";
	my $n = 0;
	for my $b (unpack('C*', $d)) {
		print $o ($n++ % 16 ? "" : "\n\t"), sprintf("0x%02x,", $b);
	}
	print $o "0x00\n};\n";
	push @names, [$name, $i, length($d)];
	$i++;
}
print $o "struct os9_resource { const char *name; const uint8_t *data; size_t len; };\n";
print $o "extern const struct os9_resource os9_resources[];\n";
print $o "const struct os9_resource os9_resources[] = {\n";
print $o "\t{ \"$_->[0]\", res_$_->[1], $_->[2] },\n" for @names;
print $o "\t{ NULL, NULL, 0 }\n};\n";
close $o;
