#!/usr/bin/env perl

# Write the automake fragment shipping and installing the manual's assets.
#
# Parses the manual's HTML, resolves every local src and href reference against
# the manual's directory, and writes one automake data variable per asset
# directory, so make dist and make install carry exactly the files the manual
# references. The generated example gallery stays out: only the gallery targets
# produce it.
#
# Run from the top source directory. Exits 1 with one warning line, writing
# nothing, when the HTML::Parser module is missing.

use strict;
use warnings;

use Encode qw(decode decode_utf8 encode_utf8 FB_CROAK LEAVE_SRC);
use File::Basename qw(basename dirname);
use FindBin qw($RealBin);

use lib "$RealBin/../gallery";
use GalleryBundle qw(GALLERY_DIR load_file);

die "usage: $0 FRAGMENT" unless @ARGV == 1;
exit main($ARGV[0]);

# Write the manual's asset fragment to the path the command line names; return
# the exit status.
sub main
{
	my ($fragment) = @_;
	my $status;

	if (eval { require HTML::Parser; 1 }) {
		my $spec = manual_spec();
		my @groups = group_by_directory($spec, page_assets($spec));

		write_fragment($fragment, render_fragment($spec, @groups));
		$status = 0;
	}
	elsif ($@ =~ m{\ACan't locate HTML/Parser\.pm }) {
		warn "warning: Perl module HTML::Parser is missing; $fragment not written";
		$status = 1;
	}
	else {
		# HTML::Parser is installed but failed to load.
		die $@;
	}
	return $status;
}

# Return the manual's spec: its page, the generated directories its fragment
# excludes, and how its assets install.
sub manual_spec
{
	return {
		page                 => 'doc/xnec2c.html',
		generated_dirs       => [[path_parts(GALLERY_DIR)]],
		install_dir          => '$(docdir)',
		variable_prefix      => 'dochtml',
		reference_attributes => {src => 1, href => 1},
	};
}

# Split a POSIX path into its components as PurePosixPath does: drop empty and
# '.' components and keep a leading root as '/'.
sub path_parts
{
	my ($path) = @_;
	my @root = ($path =~ m{\A/}) ? ('/') : ();

	return (@root, grep { $_ ne '' && $_ ne '.' } split m{/}, $path);
}

# Join path components into their POSIX path text; an empty list yields '.'.
sub path_string
{
	my ($parts) = @_;
	my ($first, @rest) = @$parts;
	my $text;

	if (!@$parts) {
		$text = '.';
	}
	elsif ($first eq '/') {
		$text = '/' . join('/', @rest);
	}
	else {
		$text = join('/', @$parts);
	}
	return $text;
}

# Order two component lists element by element, a prefix first, as
# PurePosixPath orders paths.
sub compare_parts
{
	my ($left, $right) = @_;
	my $order = 0;
	my $index = 0;

	while ($order == 0 && $index < @$left && $index < @$right) {
		$order = $left->[$index] cmp $right->[$index];
		$index++;
	}
	return ($order != 0) ? $order : (@$left <=> @$right);
}

# Return every reference attribute value of the spec's page, in document order.
# Attributes carrying no value report undef and register nothing.
sub page_references
{
	my ($spec) = @_;
	my @references;
	my $parser = HTML::Parser->new(
		api_version             => 3,
		empty_element_tags      => 1,
		boolean_attribute_value => undef,
		start_h                 => [sub {
			my ($attr, $attrseq) = @_;

			push @references, grep { defined } map { $attr->{$_} }
				grep { $spec->{reference_attributes}{$_} } @$attrseq;
		}, 'attr, attrseq'],
	);

	$parser->parse(decode('UTF-8', load_file($spec->{page}), FB_CROAK | LEAVE_SRC));
	$parser->eof;
	return @references;
}

# Return the page-relative path components a reference names in the page's
# tree, split per the RFC 3986 appendix B grammar. Return undef for a reference
# leaving the file tree: one carrying a scheme or network location, or an
# in-page anchor holding no path.
sub local_asset
{
	my ($reference) = @_;
	my ($scheme, $netloc, $path) = $reference =~
		m{\A(?:([A-Za-z][A-Za-z0-9+.\-]*):)?(?://([^/?#]*))?([^?#]*)}s;
	my $asset;

	if (defined $scheme || (defined $netloc && $netloc ne '') || $path eq '') {
		$asset = undef;
	}
	else {
		$asset = [path_parts(percent_decode($path))];
	}
	return $asset;
}

# Decode a path's percent escapes as UTF-8 octets, replacing malformed
# sequences with U+FFFD.
sub percent_decode
{
	my ($path) = @_;
	my $octets = encode_utf8($path);

	$octets =~ s/%([0-9A-Fa-f]{2})/chr hex $1/ge;
	return decode_utf8($octets);
}

# Return whether asset lies under a directory only a build target writes.
sub is_generated
{
	my ($spec, $asset) = @_;

	return scalar grep { is_under($asset, $_) } @{$spec->{generated_dirs}};
}

# Return whether directory's components lead asset's, as
# PurePosixPath.is_relative_to tests.
sub is_under
{
	my ($asset, $directory) = @_;
	my $count = @$directory;

	return $count <= @$asset
		&& !grep { $asset->[$_] ne $directory->[$_] } 0 .. $count - 1;
}

# Die unless asset names an existing file inside the page's directory.
sub validate_asset
{
	my ($spec, $reference, $asset) = @_;
	my $page_dir = dirname($spec->{page});
	my $source = "$page_dir/" . path_string($asset);

	die "$spec->{page}: reference \"$reference\" leaves $page_dir; expected a path inside it"
		if (@$asset && $asset->[0] eq '/') || grep { $_ eq '..' } @$asset;
	die "$spec->{page}: reference \"$reference\" names $source, which is no file"
		unless -f encode_utf8($source);
	return;
}

# Return the page-relative files the spec's page references, ordered as
# PurePosixPath orders them. The page itself installs as documentation in its
# own right, so a reference back to it registers no asset.
sub page_assets
{
	my ($spec) = @_;
	my $page_self = basename($spec->{page});
	my %assets;

	for my $reference (page_references($spec)) {
		my $asset = local_asset($reference);

		next if !defined $asset
			|| path_string($asset) eq $page_self
			|| is_generated($spec, $asset);
		validate_asset($spec, $reference, $asset);
		$assets{path_string($asset)} = $asset;
	}
	return sort { compare_parts($a, $b) } values %assets;
}

# Return an empty asset group naming directory's variable stem and install
# path.
sub asset_directory
{
	my ($spec, $directory) = @_;
	my %group = (directory => $directory, assets => []);

	if (!@$directory) {
		$group{stem} = $spec->{variable_prefix};
		$group{install_path} = $spec->{install_dir};
	}
	else {
		(my $suffix = path_string($directory)) =~ s/[^A-Za-z0-9]/_/g;
		$group{stem} = "$spec->{variable_prefix}_$suffix";
		$group{install_path} = "$spec->{install_dir}/" . path_string($directory);
	}
	return \%group;
}

# Return the asset groups of the sorted assets, ordered by directory.
sub group_by_directory
{
	my ($spec, @assets) = @_;
	my %groups;

	for my $asset (@assets) {
		my $group = asset_directory($spec, [@$asset[0 .. $#$asset - 1]]);
		my $held = $groups{$group->{stem}} //= $group;
		my ($held_dir, $group_dir) = map { path_string($_->{directory}) } $held, $group;

		die "$spec->{page}: directories $held_dir and $group_dir share variable stem "
			. "$group->{stem}; expected one stem per directory"
			if $held_dir ne $group_dir;
		push @{$held->{assets}}, $asset;
	}
	return sort { compare_parts($a->{directory}, $b->{directory}) } values %groups;
}

# Return the automake fragment text declaring each group's data files.
sub render_fragment
{
	my ($spec, @groups) = @_;
	my $page_dir = dirname($spec->{page});
	my @lines = ("# Generated from $spec->{page} by " . basename($0)
		. '; edit the page, not this file.');

	for my $group (@groups) {
		my $stem = $group->{stem};

		push @lines, '', "${stem}dir = $group->{install_path}", "dist_${stem}_DATA =";
		push @lines, map { "dist_${stem}_DATA += $page_dir/" . path_string($_) }
			@{$group->{assets}};
	}
	return join("\n", @lines) . "\n";
}

# Write the fragment text to path as UTF-8.
sub write_fragment
{
	my ($path, $text) = @_;

	open my $file, '>:encoding(UTF-8)', $path
		or die "$path: unable to write: $!";
	print {$file} $text
		or die "$path: unable to write: $!";
	close $file
		or die "$path: unable to close: $!";
	return;
}
