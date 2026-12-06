function [q, b, P, z] = mekf_update(q, b, P, q_meas, ekf)
%MEKF_UPDATE Multiplicative EKF measurement update with a star tracker
%   quaternion. The residual is the small rotation from the estimate to the
%   measurement, in body frame: dq = q* (x) q_meas, z = 2*vec(dq).
%#codegen
    dq = qmult(qconj(q), q_meas);
    if dq(1) < 0
        dq = -dq;                 % same rotation, shortest path
    end
    z = 2 * dq(2:4);

    H = [eye(3), zeros(3)];
    R = diag(ekf.sigma_st(:).^2);
    S = H * P * H.' + R;
    K = (P * H.') / S;
    dx = K * z;

    % Reset: fold the attitude error into q, add the bias correction
    q = qmult(q, qfromrotvec(dx(1:3)));
    q = q / norm(q);
    b = b + dx(4:6);

    % Joseph form keeps P symmetric positive definite
    IKH = eye(6) - K * H;
    P = IKH * P * IKH.' + K * R * K.';
    P = 0.5 * (P + P.');
end
