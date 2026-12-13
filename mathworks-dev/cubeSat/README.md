# CubeSat attitude simulation (cubesat_adcs)

3U CubeSat with reaction wheels, a gyro, a star tracker, attitude guidance,
a quaternion PD controller, a multiplicative EKF (MEKF) and an orbit
(two-body + J2). MATLAB/Simulink R2023b, no toolbox block is required.
The model is used for code generation only (GRT, C API, no logging).

## Generate code

```matlab
cd <this folder>
cubeStatInitEverything            % path, dictionary, busses, main_cfg, load model
slbuild('cubesat_adcs')           % writes cubesat_adcs_grt_rtw/ (no compile)
```

or in one go: `cubeStatInitEverything('Build', true)`.

## Files

| File | Role |
|---|---|
| cubeStatInitEverything.m | Entry point, safe to re-run, never saves the .slx |
| cubesat_params.m | All parameters, synced to cubesat_adcs_data.sldd |
| cubesat_config.m | main_cfg, used only if it is missing from the dictionary |
| defineCubeSatBuses.m | BUS_* objects, synced to cubesat_adcs_data.sldd |
| mekf_propagate.m, mekf_update.m | The Kalman filter, called by the MEKF block |
| qmult.m, qconj.m, qfromrotvec.m, skew.m | Quaternion helpers |
| cubesat_param_list.m | Every parameter with meaning and units |
| plotCubeSat*.m | Plots (need signal logging, which is off for codegen) |
| legacy/building_scripts/ | One-time scripts that built and migrated the model. Do not run them: setupCubeSat('Rebuild', true) overwrites cubesat_adcs.slx |

## Conventions

Quaternions are scalar first, Hamilton product, body relative to inertial:
`q_dot = 0.5 * q (x) [0; w]`. The MEKF error is in body frame:
`q_true = q_est (x) dq(dtheta)`.

Add `slprj/`, `*.slxc` and `*.asv` to .gitignore.
