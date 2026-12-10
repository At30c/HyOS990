#!/usr/bin/env perl
# HyOS990: rewrites the MIVI algorithm engine graphs (odm/etc/camera/xiaomi/*.json with a
# PipelineName) for the plugins a device actually has. Every node whose plugin is missing is
# bypassed: each of its output links is joined to the link into the input of the same port (or
# port 0, or any input), its input links are dropped, and the node is removed. Inputs from nodes
# that stay and that SourceBuffer port 0 reaches win, so the photo graphs keep swjpegencode
# when hwjpeg is missing. Where the rodin graph read SourceBuffer port 3 (the multi-frame
# input, with no RAW anchor on port 0 here), the SourceBuffer port-0 links move to port 3.
# Of com.xiaomi.plugin.hwproc (ours, plugins/hwproc: CPU multi-frame noise reduction) only the
# Mfnr* nodes stay, fed by the multi-frame port alone; its other rodin nodes (RAW conversions, BSS,
# scaling) are bypassed as missing. Built-in nodes (empty NodeName and
# com.xiaomi.plugin.virtual) stay. The engine fails a whole graph (MiaOfflineSession::buildGraph)
# when one node cannot load its plugin, and then crashes in Pipeline::postProcTask (05/12/2026).
# Usage: perl scripts/micam_graphs.pl [--raw PIPELINE,...] PLUGIN_DIR FILE...   (files are
# rewritten in place, comments dropped; prints one line per changed graph). --raw names the
# pipelines whose source is RAW16 (see the RAW pipelines below). By At30c, GPL-3.0-or-later.
use strict;
use warnings;
use JSON::PP;
use File::Find;

my %raw_pipelines;
if (@ARGV && $ARGV[0] eq '--raw') {
    shift;
    %raw_pipelines = map { $_ => 1 } grep { length } split /,/, shift // '';
}
my ($plugins, @files) = @ARGV;
die "Usage: $0 [--raw PIPELINE[,PIPELINE...]] PLUGIN_DIR FILE...\n" unless defined $plugins && -d $plugins && @files;
# rodin's ArcSoft RAW plugins: kept in the --raw pipelines only.
my $raw_plugin = qr/^com\.xiaomi\.plugin\.(?:rawsuperlight\w*|arcrawhdr|rawhdranchor|arcsoftsr|sranchor)$/;
my %have = ('' => 1, 'com.xiaomi.plugin.virtual' => 1);
find(sub { $have{$1} = 1 if /^(com\.xiaomi\.plugin\..+)\.so$/ }, $plugins);

my $json = JSON::PP->new->canonical->pretty;
for my $file (@files) {
    open my $in, '<', $file or die "$file: $!\n";
    local $/;
    my $text = <$in>;
    close $in;
    $text =~ s{("(?:\\.|[^"\\])*")|//[^\n]*|/\*.*?\*/}{defined $1 ? $1 : ''}gse;
    my $graph = eval { decode_json($text) };
    next unless ref $graph eq 'HASH' && defined $graph->{PipelineName};
    my $nodes = $graph->{NodesList}{Node} // [];
    my $links = $graph->{PortLinkages}{Link} // [];
    my @orig = @$links;
    # Our hwproc runs the MFNR nodes only (the reference choice of BSS is part of its merge), and
    # only those that read the multi-frame port 3: rodin's MFNR takes the RAW anchor (Raw2Yuv) on
    # port 0 and the YUV burst on port 3, and with no RAW stream here a node with two fed input
    # ports waits for both, so a kept node keeps its port-3 input alone. The MFNR nodes without a
    # port-3 input (dual bokeh, the second SuperHD stage) are bypassed as before (08/12/2026).
    my %multi = map { $_->{DstPort}{NodeInstance} => 1 } grep { ($_->{DstPort}{PortId} // 0) == 3 } @$links;
    my %kept_mfnr = map { $_->{NodeInstance} => 1 }
        grep { $have{'com.xiaomi.plugin.hwproc'} && ($_->{NodeName} // '') eq 'com.xiaomi.plugin.hwproc'
               && $_->{NodeInstance} =~ /^Mfnr/ && $multi{$_->{NodeInstance}} } @$nodes;
    # The RAW pipelines (--raw, one mode at a time, scripts/micam_stack.sh) get RAW16 on
    # SourceBuffer port 0: they keep rodin's ArcSoft RAW plugin nodes, and our hwproc develops the
    # RAW in the Raw2Yuv* nodes (docs/micam-raw2yuv.md, 09/12/2026). Their other hwproc nodes
    # (Raw2Raw*: the MediaTek RAW-domain steps; Yuv2Yuv*) are bypassed, the RAW passing through.
    # Every other graph bypasses the RAW plugin nodes even when the plugin is installed: the super
    # night plugin also sits in SatSnapshot, whose source is YUV here.
    my $raw_graph = $raw_pipelines{$graph->{PipelineName}} ? 1 : 0;
    # The super night node of a RAW pipeline runs our hwproc RAW burst merge (plugins/hwproc/
    # rawmerge.cpp): rodin's ArcSoft one does not compute on the Mali-G77 (docs/micam-raw-plugins.md,
    # 09/12/2026). The instance name stays, so the engine pruner's RawSuperlightInstance rules hold.
    my $renamed = 0;
    if ($raw_graph && $have{'com.xiaomi.plugin.hwproc'}) {
        for my $node (@$nodes) {
            next unless ($node->{NodeName} // '') =~ /^com\.xiaomi\.plugin\.rawsuperlight/;
            $node->{NodeName} = 'com.xiaomi.plugin.hwproc';
            ++$renamed;
        }
    }
    my %kept_raw2yuv = map { $_->{NodeInstance} => 1 }
        grep { $raw_graph && $have{'com.xiaomi.plugin.hwproc'} && ($_->{NodeName} // '') eq 'com.xiaomi.plugin.hwproc'
               && $_->{NodeInstance} =~ /^(?:Raw2Yuv|RawSuperlight)/ } @$nodes;
    my @gone = grep { !$have{$_->{NodeName} // ''}
                      || (!$raw_graph && ($_->{NodeName} // '') =~ $raw_plugin)
                      || (($_->{NodeName} // '') eq 'com.xiaomi.plugin.hwproc'
                          && !$kept_mfnr{$_->{NodeInstance}} && !$kept_raw2yuv{$_->{NodeInstance}}) } @$nodes;
    $links = [grep { !$kept_mfnr{$_->{DstPort}{NodeInstance}} || ($_->{DstPort}{PortId} // 0) == 3 } @$links];
    # rodin's realtime video graphs (rearsimplevideo...) put only pass-through nodes between the
    # source and the sinks: com.xiaomi.plugin.virtual and the movie effects, which the engine
    # prunes per frame by NodeMask. It then left the three sinks on the source port with a single
    # newMemcpyInstance writing them all in the BLOB format of port 2, and every video frame failed
    # with GetOutputError (06/12/2026). Such graphs are collapsed below (the movie effects are
    # lost), so that the sinks get one scaler each. That is decided on the nodes left after the
    # bypass; a graph with nothing to bypass is checked here.
    my $passthrough = qr/^com\.xiaomi\.plugin\.(?:virtual|movieeffect\w*)$/;
    my $only_pass = sub { @_ && !grep { ($_->{NodeName} // '') !~ $passthrough } @_ };
    next unless @gone || $renamed || $only_pass->(@$nodes);
    my %gone = map { $_->{NodeInstance} => 1 } @gone;
    # The Ultra HDR gain map branch (rodin: RAW HDR -> GainMap -> SkinInstance port 1 -> flip,
    # effect -> watermark port 4 -> GainMapPostProc -> jpegrAggr) needs the RAW HDR output. With
    # the gainmap plugin missing the bypass joined that branch to the main image, which then went
    # through flip and effect twice into the watermark's gain map input (06/12/2026). The links
    # downstream of a missing GainMap node are cut, port by port (a node's input port p carries
    # on to its output port p), and so are the links into it; the nodes left idle go below.
    if (my @gainmap = grep { ($_->{NodeName} // '') eq 'com.xiaomi.plugin.gainmap' } @gone) {
        my %gm = map { $_->{NodeInstance} => 1 } @gainmap;
        my (%taint, @todo);
        for (@$links) {
            next unless $gm{$_->{SrcPort}{NodeInstance}};
            push @todo, [$_->{DstPort}{NodeInstance}, $_->{DstPort}{PortId} // 0];
        }
        while (my $t = shift @todo) {
            next if $taint{"$t->[0]:$t->[1]"}++;
            for (@$links) {
                next unless $_->{SrcPort}{NodeInstance} eq $t->[0] && ($_->{SrcPort}{PortId} // 0) == $t->[1];
                push @todo, [$_->{DstPort}{NodeInstance}, $_->{DstPort}{PortId} // 0];
            }
        }
        $links = [grep {
            !$gm{$_->{SrcPort}{NodeInstance}} && !$gm{$_->{DstPort}{NodeInstance}}
                && !$taint{"$_->{SrcPort}{NodeInstance}:" . ($_->{SrcPort}{PortId} // 0)}
                && !$taint{"$_->{DstPort}{NodeInstance}:" . ($_->{DstPort}{PortId} // 0)}
        } @$links];
    }
    # Our mivistreamformat.json gives every photographer one input format, and the paths are
    # followed from SourceBuffer port 0 (the multi-frame port 3 is added at the end, below).
    # $fed{node}{port} marks the output ports a path from a port-0 source reaches, per port: a
    # node passes input port p to output port p (rodin's Idle and MFNR carry port 0 and port 3
    # apart); with one input port, or no input on p, any reached input reaches the output.
    my (%in, %fed, %hit);
    push @{$in{$_->{DstPort}{NodeInstance}}{$_->{DstPort}{PortId} // 0}}, $_->{SrcPort} for @$links;
    # A kept MFNR node reads port 3 only, so its output is reached from port 3: without that no
    # path from port 0 went past it, the hwjpeg bypass lost its swjpegencode preference and the
    # SatSnapshot watermark output went straight to the JPEG sink (08/12/2026: raw YUV saved as
    # the photo).
    my $src3 = %kept_mfnr ? 1 : 0;
    my $src_reached = sub {
        my ($src) = @_;
        if ($src->{NodeInstance} =~ /^SourceBuffer/) {
            my $port = $src->{PortId} // 0;
            return $port == 0 || ($src3 && $port == 3);
        }
        return $fed{$src->{NodeInstance}}{$src->{PortId} // 0};
    };
    for (my $more = 1; $more;) {
        $more = 0;
        for my $node (keys %in) {
            $hit{$node}{$_} = grep { $src_reached->($_) } @{$in{$node}{$_}} for keys %{$in{$node}};
            my @ports = keys %{$in{$node}};
            my $any = grep { $hit{$node}{$_} } @ports;
            for my $link (grep { $_->{SrcPort}{NodeInstance} eq $node } @$links) {
                my $port = $link->{SrcPort}{PortId} // 0;
                my $now = @ports == 1 || !exists $in{$node}{$port} ? $any : $hit{$node}{$port};
                next if !$now || $fed{$node}{$port};
                $fed{$node}{$port} = 1;
                $more = 1;
            }
        }
    }
    for my $node (@gone) {
        my $id = $node->{NodeInstance};
        # Each output port takes the input of the same port (video graphs carry a second path on
        # port 1, 05/12/2026), else the input of port 0, else any input.
        my %feeds;
        for my $link (@$links) {
            next unless $link->{DstPort}{NodeInstance} eq $id;
            $feeds{$link->{DstPort}{PortId} // 0} //= $link;
        }
        # An input from a node that stays wins over one from a bypassed node: rodin's photo graphs
        # end in hwjpeg (port 0, missing) and swjpegencode (port 1, present) both feeding
        # jpegrAggr, and following port 0 alone sent raw YUV to the JPEG sink (05/12/2026).
        # Next comes a bypassed node that a path from SourceBuffer port 0 reaches (%fed below),
        # then the port order; a node no such path reaches never wins over one it does.
        my $reached = $src_reached;
        my @order = sort { $a <=> $b } keys %feeds;
        my @next;
        for my $link (@$links) {
            next if $link->{DstPort}{NodeInstance} eq $id;
            if ($link->{SrcPort}{NodeInstance} eq $id) {
                my $port = $link->{SrcPort}{PortId} // 0;
                my @try = grep { defined } map { $feeds{$_} } $port, 0, @order;
                my ($feed) = grep { !$gone{$_->{SrcPort}{NodeInstance}} && $reached->($_->{SrcPort}) } @try;
                ($feed) = grep { $reached->($_->{SrcPort}) } @try unless $feed;
                $feed //= $try[0];
                next unless $feed;
                my %src = %{$feed->{SrcPort}};
                push @next, { SrcPort => \%src, DstPort => $link->{DstPort} };
                next;
            }
            push @next, $link;
        }
        $links = \@next;
    }
    # A node left with no output link (a virtual node that only fed bypassed nodes) aborts the
    # engine in Pipeline::getOutputLinks (05/12/2026): such nodes go too, until none is left.
    my %drop = map { $_->{NodeInstance} => 1 } @gone;
    # A built-in virtual sink (rodin's preview graphs: WPEPQ port 0 -> virtualSinkbuffer ->
    # AsdAsync) is also the session's sink of its port: the realtime post-processor sends one
    # output per configured app stream and the app's YUV stream (useCase 0x10002) is the port-0
    # one. Dropping it left that stream unfilled and cameraserver's in-flight list grew without
    # end (06/12/2026). Left with no output, its input links go to SinkBuffer on the same port.
    my %out = map { $_->{SrcPort}{NodeInstance} => 1 } @$links;
    my $vsink;  # the dropped virtual sink, put back below when two sinks share a source port
    for my $node (@$nodes) {
        my $id = $node->{NodeInstance};
        next if $drop{$id} || $out{$id} || ($node->{NodeName} // '') ne '' || $id !~ /sinkbuffer/i;
        $_->{DstPort} = { %{$_->{DstPort}}, NodeInstance => 'SinkBuffer' }
            for grep { $_->{DstPort}{NodeInstance} eq $id } @$links;
        $vsink = $node if $id =~ /^virtualSinkbuffer$/i;
        $drop{$id} = 1;
        push @gone, $node;
    }
    for (;;) {
        my %feeds = map { $_->{SrcPort}{NodeInstance} => 1 } @$links;
        my @idle = grep { !$drop{$_->{NodeInstance}} && !$feeds{$_->{NodeInstance}} } @$nodes;
        last unless @idle;
        for my $node (@idle) {
            $drop{$node->{NodeInstance}} = 1;
            push @gone, $node;
        }
        $links = [grep { !$drop{$_->{DstPort}{NodeInstance}} } @$links];
    }
    # In rodin's photo graphs SourceBuffer port 0 carries the RAW anchor frame and port 3 the
    # YUV frames of a multi-frame capture (BSS, then MFNR); the core sends the internal YUV
    # stream to port 3 (MihalMFNRPhotographer, Photographer::decideMialgoPortBufferSentTo,
    # device runs 05-06/12/2026). Our configuration has no RAW stream, so port 0 never gets an
    # image, and a node with links from both ports into one input waits for both forever
    # (06/12/2026: getInputImage of virtualInstanceAnchorToGainmap never returned). When the
    # original graph read port 3, the SourceBuffer port-0 links are moved to port 3.
    if (grep { $_->{SrcPort}{NodeInstance} =~ /^SourceBuffer/ && ($_->{SrcPort}{PortId} // 0) == 3 } @orig) {
        $_->{SrcPort} = { %{$_->{SrcPort}}, PortId => 3 }
            for grep { $_->{SrcPort}{NodeInstance} =~ /^SourceBuffer/ && !($_->{SrcPort}{PortId} // 0) } @$links;
    }
    # rodin's photo graphs send the watermark's main output (port 0, a Gralloc buffer) to the
    # MediaTek hwjpeg and a second output (port 1) to swjpegencode. The watermark sizes only its
    # main output for the frame it draws (customizeOutBufferFormats: 4464x3024 from 4032x3024);
    # fed from port 1, swjpegencode got a 4032x3024 buffer the plugin wrote frame rows into, and
    # the photo came out sheared (06/12/2026). With hwjpeg missing, swjpegencode takes the port
    # (and its buffer type) the source node fed hwjpeg from, the lowest one when there are two.
    my %name = map { $_->{NodeInstance} => $_->{NodeName} // '' } @$nodes;
    for my $link (@$links) {
        next unless ($name{$link->{DstPort}{NodeInstance}} // '') eq 'com.xiaomi.plugin.swjpegencode';
        my $src = $link->{SrcPort}{NodeInstance};
        my ($main) = sort { ($a->{SrcPort}{PortId} // 0) <=> ($b->{SrcPort}{PortId} // 0) }
            grep { $_->{SrcPort}{NodeInstance} eq $src && $gone{$_->{DstPort}{NodeInstance}}
                   && ($name{$_->{DstPort}{NodeInstance}} // '') eq 'com.xiaomi.plugin.hwjpeg' } @orig;
        next unless $main;
        my %port = %{$main->{SrcPort}};
        delete $port{PortFormat};
        $link->{SrcPort} = \%port;
    }
    my %seen;
    $links = [grep { !$seen{join ',', @{$_->{SrcPort}}{qw(NodeInstance PortId)},
                                      @{$_->{DstPort}}{qw(NodeInstance PortId)}}++ } @$links];
    # The collapse of a pass-through-only graph: each sink link is traced back through the
    # pass-through nodes to its SourceBuffer port and linked to it directly (no port format).
    my $collapsed = 0;
    my @left = grep { !$drop{$_->{NodeInstance}} } @$nodes;
    if ($only_pass->(@left) && 1 < grep { $_->{DstPort}{NodeInstance} =~ /^SinkBuffer/ } @$links) {
        my %pass = map { $_->{NodeInstance} => 1 } @left;
        my %into;
        push @{$into{$_->{DstPort}{NodeInstance}}}, $_ for @$links;
        my @direct;
        for my $link (grep { $_->{DstPort}{NodeInstance} =~ /^SinkBuffer/ } @$links) {
            my ($src, %loop) = ($link->{SrcPort});
            while ($pass{$src->{NodeInstance}} && !$loop{$src->{NodeInstance}}++) {
                my @up = @{$into{$src->{NodeInstance}} // []};
                my ($same) = grep { ($_->{DstPort}{PortId} // 0) == ($src->{PortId} // 0) } @up;
                $src = ($same // $up[0] // last)->{SrcPort};
            }
            die "$file: sink $link->{DstPort}{NodeInstance} not reached from a SourceBuffer\n"
                unless $src->{NodeInstance} =~ /^SourceBuffer/;
            push @direct, { SrcPort => { NodeInstance => $src->{NodeInstance}, PortId => $src->{PortId} // 0 },
                            DstPort => { NodeInstance => $link->{DstPort}{NodeInstance},
                                         PortId => $link->{DstPort}{PortId} // 0 } };
        }
        $collapsed = keys %pass;
        $drop{$_} = 1 for keys %pass;
        push @gone, grep { $pass{$_->{NodeInstance}} } @$nodes;
        $links = \@direct;
    }
    # The engine puts one newMemcpyInstance between SourceBuffer and the sinks it feeds directly;
    # with two sinks on one source port that node got the same input twice and waited for the
    # second image forever (06/12/2026, SimplePreview with SinkBuffer and SinkBuffer1). Each
    # such sink gets its own memcpy node (the scaler; rodin's normalpreview declares memcpy the
    # same way). A realtime source port hands its image to one node only (two scalers on it: the
    # second waited for frame 0 forever, and the post-processor queue grew by one per frame), and
    # a node whose output port feeds both a sink and another node gets two output images on that
    # port, the second one the sink's, which the memcpy plugin never writes (the app preview
    # stayed green, 06/12/2026). So the graph takes rodin's shape: the source feeds the scaler of
    # the port-0 sink through the virtual sink put back (rodin: WPEPQ -> virtualSinkbuffer ->
    # AsdAsync; it is the port-0 sink and also an image source), and the virtual sink feeds the
    # scalers of the other sinks, which copy the already scaled image.
    my %direct;
    for my $link (@$links) {
        next unless $link->{DstPort}{NodeInstance} =~ /^SinkBuffer/
            && $link->{SrcPort}{NodeInstance} =~ /^SourceBuffer/;
        push @{$direct{join ',', $link->{SrcPort}{NodeInstance}, $link->{SrcPort}{PortId} // 0}}, $link;
    }
    my @scalers;
    for my $key (sort keys %direct) {
        my @group = sort { ($a->{DstPort}{PortId} // 0) <=> ($b->{DstPort}{PortId} // 0) } @{$direct{$key}};
        next unless @group > 1;
        die "$file: two sinks on one source port and no memcpy plugin\n" unless $have{'com.xiaomi.plugin.memcpy'};
        # A graph without one (frontdualviewvideo) gets one as rodin declares it.
        $vsink //= { NodeName => "", NodeInstance => "virtualSinkbuffer",
                      NodeProperty => [{ NodePropertyName => "NodeMask", NodePropertyValue => 1536 }] }
            unless grep { $_->{NodeInstance} eq "virtualSinkbuffer" } @$nodes, @scalers;
        push @$nodes, $vsink if $vsink && !grep { $_ == $vsink } @$nodes;
        die "$file: two sinks on one source port and no virtual sink for port 0\n"
            unless $vsink && $group[0]{DstPort}{NodeInstance} =~ /^SinkBuffer0?$/ && !($group[0]{DstPort}{PortId} // 0);
        my $v = $vsink->{NodeInstance};
        delete $drop{$v};
        --$#gone if @gone && $gone[-1] == $vsink;
        $vsink = undef;  # one source port only
        # Each scaler is named after the port of its sink: the engine customization library
        # (micam_adapter/custom/engine_custom.cpp) cuts hyosScaleInstance<port> for the sinks a
        # video request has no buffer for.
        for my $link (@group) {
            my $id = 'hyosScaleInstance' . ($link == $group[0] ? 0 : $link->{DstPort}{PortId} // 0);
            push @scalers, { NodeName => 'com.xiaomi.plugin.memcpy', NodeInstance => $id };
            if ($link == $group[0]) {
                push @$links, { SrcPort => { NodeInstance => $id, PortId => 0 },
                                DstPort => { NodeInstance => $v, PortId => 0 } };
            } else {
                push @$links, { SrcPort => { NodeInstance => $id, PortId => 0 }, DstPort => $link->{DstPort} };
                $link->{SrcPort} = { NodeInstance => $v, PortId => 0 };
            }
            $link->{DstPort} = { NodeInstance => $id, PortId => 0 };
        }
        # The engine customization library cuts the scalers of the sinks a video request has no
        # buffer for; a virtual sink left without children is pruned with the whole chain up to
        # the source (06/12/2026: no link left, no frame). rodin's virtual sinks always feed an
        # AsdAsync node, the one node without outputs the engine accepts by name
        # (Pipeline::getOutputLinks aborts on any other instance whose output links are gone).
        # Its plugin is MediaTek-only, so the terminal runs the memcpy plugin, which does nothing
        # without an output buffer.
        unless (grep { $_->{NodeInstance} eq 'AsdAsyncInstance0' && !$drop{$_->{NodeInstance}} } @$nodes, @scalers) {
            # rodin's MediaTek one was bypassed above; ours takes its name.
            @$nodes = grep { $_->{NodeInstance} ne 'AsdAsyncInstance0' } @$nodes;
            delete $drop{AsdAsyncInstance0};
            push @scalers, { NodeName => 'com.xiaomi.plugin.memcpy', NodeInstance => 'AsdAsyncInstance0',
                             NodeProperty => [{ NodePropertyName => 'NodeMask', NodePropertyValue => 1 }] };
            push @$links, { SrcPort => { NodeInstance => $v, PortId => 0 },
                            DstPort => { NodeInstance => 'AsdAsyncInstance0', PortId => 0 } };
        }
    }
    push @$nodes, @scalers;
    # rodin's capture graphs start from RAW (a MediaTek Raw2Yuv node converted it); on Exynos the
    # source is YUV from the Samsung HAL, in NV21 byte order (the preview colors are right when it
    # is copied as NV21, 05/12/2026). The RAW port formats left on the remaining links become
    # YUV420_NV21, so the engine does not build RAW images for the YUV-only nodes (swflip...).
    # A RAW graph keeps them: its source is RAW16. There a link into a RAW16 port takes RAW16 at
    # its source too: rodin marks the super night output P010 while every consumer of it reads
    # RAW16 (RawEllc, Raw2RawRawHdr in SatSnapshot), and after the bypass that P010 port fed our
    # Raw2Yuv node directly.
    my $raw = 0;
    if ($raw_graph) {
        for my $link (@$links) {
            next unless ($link->{DstPort}{PortFormat} // '') eq 'RAW16'
                && defined $link->{SrcPort}{PortFormat} && $link->{SrcPort}{PortFormat} ne 'RAW16';
            $link->{SrcPort} = { %{$link->{SrcPort}}, PortFormat => 'RAW16' };
            ++$raw;
        }
    }
    for my $link ($raw_graph ? () : @$links) {
        for my $port ($link->{SrcPort}, $link->{DstPort}) {
            next unless defined $port->{PortFormat} && $port->{PortFormat} =~ /^RAW/;
            $port->{PortFormat} = 'YUV420_NV21';
            ++$raw;
        }
    }
    # The multi-frame branch of rodin's graphs is 10-bit (P010 from the MediaTek ISP); the Samsung
    # HAL sends 8-bit NV21, which our MFNR reads and writes: in a graph with a kept MFNR node the
    # P010 port formats become YUV420_NV21 too.
    if (grep { $kept_mfnr{$_->{NodeInstance}} && !$drop{$_->{NodeInstance}} } @$nodes) {
        for my $link (@$links) {
            for my $port ($link->{SrcPort}, $link->{DstPort}) {
                next unless ($port->{PortFormat} // '') eq 'P010';
                $port->{PortFormat} = 'YUV420_NV21';
                ++$raw;
            }
        }
    }
    $graph->{NodesList}{Node} = [grep { !$drop{$_->{NodeInstance}} } @$nodes];
    $graph->{PortLinkages}{Link} = $links;
    open my $out, '>', $file or die "$file: $!\n";
    print $out $json->encode($graph);
    close $out;
    printf "%s: %d of %d nodes bypassed (%d pass-through collapsed), %d links, %d RAW/P010 ports as NV21%s\n",
        $graph->{PipelineName}, scalar @gone, scalar @$nodes, $collapsed, scalar @$links, $raw,
        $raw_graph ? sprintf(' (RAW source: ports into RAW16 aligned instead), %d hwproc RAW node(s) kept, %d super'
                             . ' night node(s) on our RAW merge',
                             scalar(grep { $kept_raw2yuv{$_->{NodeInstance}} } @{$graph->{NodesList}{Node}}), $renamed) : '';
}
