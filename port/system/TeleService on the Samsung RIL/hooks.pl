# HyOS990: hooks of QcMiuiEsimManager$QcAidlEsimInner (TeleService) to com.android.phone.HyosEsimSamsung.
# Each method must match exactly once (stdin -> stdout). GPL-3.0-or-later.
local $/; my $s = <STDIN>;
my $h = "Lcom/android/phone/HyosEsimSamsung;";
my %hooks = (
    "getCurrentSimType()I" =>
        "    invoke-static {}, ${h}->handles()Z\n\n    move-result v0\n\n    if-eqz v0, :hyos_esim_qc\n\n"
      . "    invoke-static {}, ${h}->currentSimType()I\n\n    move-result v0\n\n    return v0\n\n    :hyos_esim_qc\n",
    "setEsimStateEx(I)I" =>
        "    invoke-static {}, ${h}->handles()Z\n\n    move-result v0\n\n    if-eqz v0, :hyos_esim_qc\n\n"
      . "    invoke-static {p1}, ${h}->setState(I)I\n\n    move-result v0\n\n    return v0\n\n    :hyos_esim_qc\n",
);
for my $sig (sort keys %hooks) {
    my $n = ($s =~ s/(^\.method public \Q$sig\E\n    \.locals [1-9]\d*\n)/$1\n$hooks{$sig}/m);
    $n == 1 or die "unexpected QcAidlEsimInner method $sig ($n)\n";
}
print $s;
