function plotCubeSatAttitude(out, varargin)
%PLOTCUBESATATTITUDE Attitude "trajectory" of a cubesat_adcs run.
%   out = sim('cubesat_adcs');
%   plotCubeSatAttitude(out)                     % 3 figures
%   plotCubeSatAttitude(out, 'Animate', true)    % plus a 3D animation
%   plotCubeSatAttitude(out, 'Animate', true, 'Speed', 20)  % 20x real time
%
%   The model simulates ATTITUDE only (where the satellite points), not its
%   orbit. So the "trajectory" here is the path the body axes trace on the
%   unit sphere, seen from the inertial frame.
%
%   FRAMES
%     I (inertial)  Fixed, non-rotating axes X_I, Y_I, Z_I. The model does
%                   not tie them to anything physical. In a real mission
%                   this would be ECI (Earth-centred inertial, J2000).
%     B (body)      Fixed to the CubeSat, origin at the centre of mass.
%                   x_B, y_B along the 10 cm sides, z_B along the 34 cm
%                   long axis. The star tracker looks along +z_B, and the
%                   three reaction wheels spin about x_B, y_B, z_B.
%   QUATERNION q = [qs; qx; qy; qz], scalar first, Hamilton product.
%     q is the attitude of B relative to I. It maps body vectors to
%     inertial ones:  v_I = q (x) [0; v_B] (x) q*  =  R(q) * v_B.
%     Columns of R(q) are the body axes written in inertial coordinates.
%     q = [1;0;0;0] means B is aligned with I (the initial attitude).
%
%   Figure 1  Body axes on the unit sphere (inertial view): true path
%             (solid) and reference path from Guidance (dashed).
%   Figure 2  Euler angles roll, pitch, yaw of B relative to I (ZYX
%             sequence: R = Rz(yaw) * Ry(pitch) * Rx(roll)), true vs ref.
%   Figure 3  Body rates w_true (rad/s shown in deg/s).
%
%   Uses the logged signals q_true, q_ref, w_true. Self-contained: no
%   helper files needed.

    opts = inputParser;
    addParameter(opts, 'Animate', false, @islogical);
    addParameter(opts, 'Speed', 20, @(x) isnumeric(x) && x > 0);
    parse(opts, varargin{:});

    ls = out.logsout;
    [tT, qT] = sig(ls, 'q_true');    % continuous, every solver step
    [tR, qR] = sig(ls, 'q_ref');     % discrete, Ts_fsw
    [tW, w]  = sig(ls, 'w_true');

    % Reference on the same time grid as the truth (held between samples)
    qRi = interp1(tR, qR, tT, 'previous', 'extrap');

    nT = numel(tT);
    axT = zeros(nT, 3, 3);   % axT(k, :, i) = body axis i in inertial frame
    axR = zeros(nT, 3, 3);
    eulT = zeros(nT, 3);     % [roll pitch yaw], rad
    eulR = zeros(nT, 3);
    for k = 1:nT
        RT = q2dcm(qT(k,:));  RR = q2dcm(qRi(k,:));
        axT(k,:,:) = reshape(RT, 1, 3, 3);
        axR(k,:,:) = reshape(RR, 1, 3, 3);
        eulT(k,:) = dcm2eul(RT);
        eulR(k,:) = dcm2eul(RR);
    end

    lbl = {'x_B', 'y_B', 'z_B'};
    col = lines(3);

    % --- Figure 1: body axes on the unit sphere ---------------------------
    figure('Name', 'Attitude trajectory (inertial view)');
    [sx, sy, sz] = sphere(36);
    surf(sx, sy, sz, 'FaceAlpha', 0.05, 'EdgeAlpha', 0.15, ...
         'FaceColor', [0.6 0.6 0.6]);
    hold on; axis equal; grid on; view(135, 25);
    quiver3(0,0,0, 1.3,0,0, 0, 'k', 'LineWidth', 1);
    quiver3(0,0,0, 0,1.3,0, 0, 'k', 'LineWidth', 1);
    quiver3(0,0,0, 0,0,1.3, 0, 'k', 'LineWidth', 1);
    text(1.4,0,0,'X_I'); text(0,1.4,0,'Y_I'); text(0,0,1.4,'Z_I');
    h = gobjects(1, 3);
    for i = 1:3
        h(i) = plot3(axT(:,1,i), axT(:,2,i), axT(:,3,i), '-', ...
                     'Color', col(i,:), 'LineWidth', 2);
        plot3(axR(:,1,i), axR(:,2,i), axR(:,3,i), '--', ...
              'Color', col(i,:), 'LineWidth', 1);
        plot3(axT(1,1,i), axT(1,2,i), axT(1,3,i), 'o', 'Color', col(i,:));
        plot3(axT(end,1,i), axT(end,2,i), axT(end,3,i), 's', ...
              'Color', col(i,:), 'MarkerFaceColor', col(i,:));
    end
    legend(h, lbl, 'Location', 'northeastoutside');
    title({'Tips of the body axes seen from the inertial frame', ...
           'solid = true, dashed = reference, o = start, \square = end'});
    xlabel('X_I'); ylabel('Y_I'); zlabel('Z_I');

    % --- Figure 2: Euler angles -------------------------------------------
    figure('Name', 'Euler angles');
    names = {'Roll (about x)', 'Pitch (about y)', 'Yaw (about z)'};
    for i = 1:3
        subplot(3, 1, i);
        plot(tT, rad2deg(eulT(:,i)), tT, rad2deg(eulR(:,i)), '--');
        grid on; ylabel([names{i} ' (deg)']);
        if i == 1
            title('Attitude of body relative to inertial, ZYX Euler angles');
            legend('true', 'reference', 'Location', 'best');
        end
    end
    xlabel('Time (s)');

    % --- Figure 3: body rates ---------------------------------------------
    figure('Name', 'Body rates');
    plot(tW, rad2deg(w)); grid on;
    legend('\omega_x', '\omega_y', '\omega_z');
    xlabel('Time (s)'); ylabel('Rate (deg/s)');
    title('True body rates \omega_B (body frame)');

    % --- Optional: 3D animation of the CubeSat ----------------------------
    if opts.Results.Animate
        animate(tT, qT, opts.Results.Speed);
    end
end

% -------------------------------------------------------------------------
function animate(t, q, speed)
%   Draws the 10 x 10 x 34 cm box (scaled) and its body axes, rotating.
    [V, F] = boxMesh([0.10 0.10 0.34] / 0.34);     % longest side = 1
    figure('Name', 'CubeSat animation');
    ax = axes; hold(ax, 'on'); axis(ax, 'equal'); grid(ax, 'on');
    lim = 1.1; axis(ax, lim * [-1 1 -1 1 -1 1]); view(ax, 135, 25);
    xlabel('X_I'); ylabel('Y_I'); zlabel('Z_I');
    hb = patch(ax, 'Vertices', V, 'Faces', F, 'FaceColor', [0.8 0.8 0.9], ...
               'FaceAlpha', 0.8);
    col = lines(3);
    ha = gobjects(1, 3);
    for i = 1:3
        ha(i) = plot3(ax, [0 0], [0 0], [0 0], 'Color', col(i,:), 'LineWidth', 3);
    end
    legend(ha, {'x_B', 'y_B', 'z_B (star tracker)'}, 'Location', 'northeastoutside');
    ht = title(ax, '');

    dtFrame = 0.05;                                 % s of wall time per frame
    tFrames = t(1):speed*dtFrame:t(end);
    for tf = tFrames
        if ~isvalid(hb), return; end                % figure closed
        k = find(t <= tf, 1, 'last');
        R = q2dcm(q(k,:));
        set(hb, 'Vertices', (R * V.').');
        for i = 1:3
            set(ha(i), 'XData', [0 R(1,i)], 'YData', [0 R(2,i)], 'ZData', [0 R(3,i)]);
        end
        set(ht, 'String', sprintf('t = %5.1f s  (%gx real time)', t(k), speed));
        drawnow;
        pause(dtFrame);
    end
end

function R = q2dcm(q)
%   Rotation matrix body -> inertial for a scalar-first unit quaternion.
    q = q(:) / norm(q);
    s = q(1); x = q(2); y = q(3); z = q(4);
    R = [1-2*(y^2+z^2), 2*(x*y - s*z), 2*(x*z + s*y);
         2*(x*y + s*z), 1-2*(x^2+z^2), 2*(y*z - s*x);
         2*(x*z - s*y), 2*(y*z + s*x), 1-2*(x^2+y^2)];
end

function e = dcm2eul(R)
%   ZYX Euler angles [roll pitch yaw] with R = Rz(yaw)*Ry(pitch)*Rx(roll).
    pitch = -asin(max(min(R(3,1), 1), -1));
    roll  = atan2(R(3,2), R(3,3));
    yaw   = atan2(R(2,1), R(1,1));
    e = [roll, pitch, yaw];
end

function [V, F] = boxMesh(dims)
%   Box centred on the origin, sides dims = [dx dy dz].
    d = dims(:).' / 2;
    V = [-1 -1 -1; 1 -1 -1; 1 1 -1; -1 1 -1; ...
         -1 -1  1; 1 -1  1; 1 1  1; -1 1  1] .* d;
    F = [1 2 3 4; 5 6 7 8; 1 2 6 5; 2 3 7 6; 3 4 8 7; 4 1 5 8];
end

function [t, d] = sig(ls, name)
%   Logged signal as time column and one row per sample
    ts = ls.getElement(name).Values;
    t  = ts.Time(:);
    d  = squeeze(ts.Data);
    if size(d, 1) ~= numel(t)
        d = d.';
    end
end
