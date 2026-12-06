function [q, b, P] = mekf_propagate(q, b, P, w_meas, ekf)
%MEKF_PROPAGATE Multiplicative EKF time update with one gyro sample.
%   State: attitude q (scalar first, body relative to inertial) and gyro
%   bias b. Covariance P (6x6) is on the error state [dtheta; db], where
%   the true attitude is q_true = q (x) dq(dtheta), dtheta in body frame.
%
%   Reference: Markley & Crassidis, Fundamentals of Spacecraft Attitude
%   Determination and Control, ch. 6.
%#codegen
    Ts = ekf.Ts;
    w  = w_meas(:) - b;

    % Attitude: exact rotation over the step with constant rate
    q = qmult(q, qfromrotvec(w * Ts));
    q = q / norm(q);

    % Error-state transition, d/dt [dth; db] = F*[dth; db] + noise
    I3 = eye(3);  Z3 = zeros(3);
    F   = [-skew(w), -I3;
             Z3,      Z3];
    FT  = F * Ts;
    Phi = eye(6) + FT + 0.5 * (FT * FT);

    % Discrete process noise (ARW sigma_v, RRW sigma_u)
    sv2 = ekf.sigma_v^2;  su2 = ekf.sigma_u^2;
    Qd = [(sv2*Ts + su2*Ts^3/3) * I3,  (-su2*Ts^2/2) * I3;
          (-su2*Ts^2/2) * I3,          (su2*Ts) * I3];

    P = Phi * P * Phi.' + Qd;
    P = 0.5 * (P + P.');
end
