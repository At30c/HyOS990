# Skipping the Find Device step of Provision

## Diagnosis

The capture `out/logs/boot-pos-configuracao-20261117T162314Z/setupwizard-logcat.txt`
records, at `:31037`–`:31050`, MIUIScout declaring
`Enter APP_SCOUT_HANG state` for the process `com.android.provision`:

- `duration=113334ms seq=2858 h=android.app.ActivityThread$H w=159`;
- main backtrace in
  `com.android.provision.activities.DefaultActivity$FindDeviceState.getLastSessionUserId(SourceFile:770)`;
- immediate caller
  `android.content.ContentProviderProxy.query(ContentProviderProxy.java:776)`;
- origin in the setup wizard queue
  `DefaultActivity$StateMachine.getNextAvailableState(SourceFile:1505)`.

In the decompiled smali,
`out/analysis/provision-decomp/smali/com/android/provision/activities/DefaultActivity$FindDeviceState.smali`,
the query to `content://com.xiaomi.finddevice.provider/lastSessionUserId` happens at
`:213`, before the log `FindDeviceState: findDevice:...,isHasXiaomiCount:...,isSessionUserIdEmpty:...`
at `:221`–`:248` and before all availability criteria at `:251`–`:302`.
Therefore, the block happens even when the step would be discarded by the normal
conditions.

`DefaultActivity$StateMachine.getNextAvailableState()` in
`DefaultActivity$StateMachine.smali:167` calls `isAvailable(true)` at `:197` and moves on
to the next state only when the result is true. That is, in this code
`true` means "this step can already be skipped", and `false` means "this step must
be shown".

## Return to the account after the first workaround

The capture `out/logs/xiaomiaccount-loop-20261117T172141Z/logcat.txt` shows that the
black screen of the provider disappeared, but the queue went back to the account:

- `:7364`: `NoAccountOrSkipActivity` delivers a result to `LoginActivity`;
- `:7422`: `LoginActivity` delivers a result to `DefaultActivity`;
- `:7542`: `com.miui.cloudservice/.ui.FindDeviceSettingsActivity` is started by
  `com.android.provision` (`rr=218379741`);
- `:7668`: `FindDeviceSettingsActivity` delivers a result to `DefaultActivity`;
- `:7820`: a new `LoginActivity` is started again by `DefaultActivity`.

In `DefaultActivity$StateMachine.smali`, `run(I)V` treats `-1` as
`transitToNext()`, `0` as `transitToPrevious()` and any other code as
`transitToOthers()`. The Find Device return is interpreted as `0`, and
`transitToPrevious()` (`:2312`–`:2397`) calls `getPreviousAvailableState()`, does
`onLeave()` and re-enters the previous state with `onEnter(canBackTo, false)`. That state
is `AccountState`, whose `getIntent()` launches
`com.xiaomi.account.action.XIAOMI_ACCOUNT_WELCOME` again.

`transitToOthers()` (`:2253`–`:2310`) pushes the current state without consulting
`isAvailable(Z)`. Therefore, changing only `FindDeviceState.isAvailable(Z)` did not
prevent that return.

## Fix

The module `system_ext/Skip Find Device`, priority 35, enabled for `y2s` and
`y2slte`, rebuilds `Provision.apk` from the HyperOS extraction and makes two edits. The
first replaces the body of `DefaultActivity$FindDeviceState.isAvailable(Z)` with:

```smali
.method public isAvailable(Z)Z
    .locals 1

    const/4 v0, 0x1

    return v0
.end method
```

This keeps the method signature, does not change the number of classes and avoids the
synchronous query to the Find Device provider. The step is no longer shown and the queue moves on to
the next state. The private method `getLastSessionUserId()` remains in the dex, but is
no longer called while evaluating the queue. The APK is signed with the project key;
the module `system/Platform signature` is still needed so that a
privileged APK signed with the project key is accepted as platform.

The second edit changes `DefaultActivity$StateMachine.run(I)V` right after the log
`run code: ` and before `PageIntercepHelper.isIngoreCode(I)`. When the current state is
`FindDeviceState` and the received code is `0`, it forces `-1` and branches to `transitToNext()`:

```smali
    iget-object v0, p0, Lcom/android/provision/activities/DefaultActivity$StateMachine;->mCurrentState:Lcom/android/provision/activities/DefaultActivity$State;

    instance-of v0, v0, Lcom/android/provision/activities/DefaultActivity$FindDeviceState;

    if-eqz v0, :cond_hyos_keep

    if-nez p1, :cond_hyos_keep

    const/4 p1, -0x1

    goto :cond_2

    :cond_hyos_keep
```

The branch depends on the current class and on code `0`; all other states and codes
keep going through the original logic, including
`PageIntercepHelper.isIngoreCode(I)`, `transitToPrevious()`, `transitToNext()` and
`transitToOthers()`. After rebuilding, `apktool` renames the labels, but the
target is still `transitToNext()`.

### Fix of the inverted branches

The first version of this second edit had both conditions inverted:
`if-nez v0` preserved precisely when the state **was** `FindDeviceState`, and
`if-eqz p1` preserved precisely code `0`. In practice, it did not fix the
Find Device return and could even force `-1` for other states with non-zero
codes. The APK installed on the device had exactly that version, confirmed
by a SHA-256 identical to the port. The capture
`out/logs/finddevice-reincidente-20261117T154034/` records the repetition
`ProvisionCTAActivity` → `FindDeviceSettingsActivity` → `ProvisionCTAActivity`.

The correct conditions are `if-eqz v0` (preserve when it is **not** Find Device) and
`if-nez p1` (preserve when the code is **not** zero). The test now validates the
block and the common target of both branches, not only the presence of
`instance-of`, `const/4` and `goto`.

## Validation

- After fixing the inverted conditions, `test_provision_finddevice.sh` was
  extended to require, in the same block, `instance-of`, `if-eqz` for a different
  state, `if-nez` for a non-zero code and only then the conversion
  to `-1`. The test with the real APK passed, as did syntax, `test_build`,
  `test_dependencies` and `test_port`. The final review repeated the test and the
  syntax check, both with a positive result.
- The first rebuild with `./build.sh y2slte --from base --to images --fast`
  was interrupted with code 130 at the user's request; log:
  `out/logs/build/20261117T184412Z.gADsju.log`. It left
  `out/port/y2slte/state/incomplete`.
- The resume from `base` completed: log
  `out/logs/build/20261117T184557Z.6EPXY4.log`, code 0. The interruption marker
  was detected, the base was recopied, 20/20 modules applied, 3 apps built
  and installed and the six EROFS images generated. `system_ext.img` was regenerated with
  `if-eqz v0`/`if-nez p1` and signed; the other images were kept.
- `bash tests/test_provision_finddevice.sh`: decompiles the real APK, applies the patches,
  rebuilds, checks the class count, verifies that `isAvailable(Z)` returns
  available and contains no provider calls/strings, checks in the generated `run(I)` the
  recognition of `FindDeviceState`, `const/4 p1, -0x1`, the branch to
  `transitToNext()` and the preservation of `transitToPrevious()`, confirms that the original
  APK was not changed and rejects a missing source. Passed.
- `bash -n build.sh scripts/*.sh tests/*.sh`, `test_build`, `test_dependencies` and
  `test_port`: passed.
- Build before the diagnosis of the inverted conditions:
  `out/logs/build/20261117T175550Z.4dDCH7.log`, code 0, with base recopied,
  20/20 modules applied, 3 apps built and installed and six EROFS images.
  `system_ext.img` was regenerated and signed, but with the first version of the patch;
  that result was superseded by the resume `20261117T184557Z.6EPXY4.log`.
- No ROM package/kernel ZIP was rebuilt in this delivery. No flash, reboot or
  change on the device.

## Limits

This is a workaround to unblock the Provision queue: it does not fix the
`com.xiaomi.finddevice.provider` provider, nor does it guarantee that there is no other blocking
step after Find Device. Validation of the next boot on the device remains
pending. If the Find Device setup is needed in the future, it will be necessary to
diagnose why the query blocks the main thread and replace the workaround with
an asynchronous wait or a guarded query.
