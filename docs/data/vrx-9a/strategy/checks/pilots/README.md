# Audit diagnostics

The first two attempts stopped before timings. Each ran six static
checks then failed on the SDL repack control for clustered edits.
The [original](initial/audit.log) uses the table vertex shader at
`e0cf7b1`. The [flat attempt](flat/audit.log) uses this
[vertex](flat/scene.vert) and [fragment](flat/scene.frag) pair.
For either case build the table probe with those shader inputs,
then use the audit environment from the
[protocol](../../../../../../benchmarks/vrx/gpu/strategy/README.md#reproduction)
and run the following command with API 0 and 1.

```bash
VK_LAYER_VALIDATE_SYNC=1 taskset -c 4-7 "$o/side/table/driven" "$api" 0 100000 0 "$o/pixels" 0 10 264
```

For diagnosis only, log the first green mismatch in each frame instead
of terminating at the first pixel. [SDL](diagnostic-0.log) and
[Vulkan](diagnostic-1.log) cover 264 steps. [Flat SDL](diagnostic-flat-0.log)
and [flat Vulkan](diagnostic-flat-1.log) cover the first 65. The failure
starts at 63 in both builds. No diagnostic binary contributed a passing
audit or measured window. The final matrix retains exact assertions.
The [other pilots](pilots.log.gz) include the original 9A.1 preflight,
short hierarchy, plan and table checks and original CLI checks.
