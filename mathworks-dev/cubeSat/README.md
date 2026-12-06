# CubeSat attitude simulation (cubesat_adcs)

3U CubeSat with reaction wheels, a gyro, a star tracker, attitude guidance,
a quaternion PD controller and a multiplicative EKF (MEKF). MATLAB/Simulink
R2023b, no toolbox block is required (Aerospace Blockset and Control System
Toolbox are not used yet).

## Run

```matlab
cd <this folder>
setupCubeSat                      % dictionary + main_cfg + model (builds it the first time)
out = sim('cubesat_adcs');
plotCubeSatResults(out);
```

`setupCubeSat('Rebuild', true)` regenerates the .slx from `buildCubeSatModel.m`.

## Files

| File | Role |
|---|---|
| setupCubeSat.m | Entry point, safe to re-run |
| cubesat_params.m | All parameters, synced to cubesat_adcs_data.sldd |
| cubesat_config.m | main_cfg (ode4, 0.05 s, single-tasking, signal logging) |
| buildCubeSatModel.m | Builds the model with add_block / add_line |
| mekf_propagate.m, mekf_update.m | The Kalman filter, called by the MEKF block |
| qmult.m, qconj.m, qfromrotvec.m, skew.m | Quaternion helpers |
| plotCubeSatResults.m | Plots |

## Conventions

Quaternions are scalar first, Hamilton product, body relative to inertial:
`q_dot = 0.5 * q (x) [0; w]`. The MEKF error is in body frame:
`q_true = q_est (x) dq(dtheta)`.

Add `slprj/`, `*.slxc` and `*.asv` to .gitignore.
