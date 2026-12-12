function [q_meas, t_meas] = StarTracker_externalized(q_true, n, t, st)
%STARTRACKER Noisy attitude quaternion, error is a small body-frame rotation.
q_meas = qmult(q_true(:), qfromrotvec(st.sigma(:) .* n(:)));
q_meas = q_meas / norm(q_meas);
if q_meas(1) < 0
    q_meas = -q_meas;
end
t_meas = t;   % time tag, the MEKF uses it to detect a new measurement