function orb = plotCubeSatOrbit(out, varargin)
%PLOTCUBESATORBIT Orbital path of the CubeSat, with its attitude on top.
%   out = sim('cubesat_adcs');
%   plotCubeSatOrbit(out)                         % default 500 km sun-synchronous-like orbit
%   plotCubeSatOrbit(out, 'Alt', 400e3, 'Inc', 51.6)   % ISS-like orbit
%   orb = plotCubeSatOrbit(out, ...)              % also return t, r, v, lat, lon
%
%   The Simulink model simulates ATTITUDE only. This function adds the
%   ORBIT as post-processing: an ideal two-body (Kepler) orbit, solved
%   exactly, no drag and no J2. The model itself is not changed. That is
%   valid here because nothing in the model depends on position yet (no
%   gravity-gradient torque, no Earth/Sun pointing).
%
%   FRAMES
%     I = ECI (Earth-centred inertial). Origin at the Earth's centre, Z_I
%         along the North pole, X_I in the equatorial plane. The model's
%         inertial frame is taken to be this frame, so q_true (body -> I)
%         can be drawn on the orbit.
%     Earth rotation for the ground track: Greenwich is assumed to be on
%         X_I at t = 0 (so longitude = right ascension at t = 0).
%
%   ORBIT INPUTS (name-value, classical Keplerian elements at t = 0)
%     'Alt'       altitude of a circular orbit, m          (default 500e3)
%     'Ecc'       eccentricity, -                          (default 0)
%                 if Ecc > 0, Alt is the PERIGEE altitude.
%     'Inc'       inclination, deg                         (default 97.4)
%     'RAAN'      right ascension of ascending node, deg   (default 0)
%     'ArgP'      argument of perigee, deg                 (default 0)
%     'TA0'       true anomaly at t = 0, deg               (default 0)
%     'NumOrbits' orbits drawn as a thin line for context  (default 1)
%
%   Figure 1  3D: Earth, the orbit (thin), the 600 s that were simulated
%             (thick) and arrows of the star tracker boresight +z_B.
%   Figure 2  Ground track (latitude vs longitude).

    p = inputParser;
    addParameter(p, 'Alt', 500e3);
    addParameter(p, 'Ecc', 0);
    addParameter(p, 'Inc', 97.4);
    addParameter(p, 'RAAN', 0);
    addParameter(p, 'ArgP', 0);
    addParameter(p, 'TA0', 0);
    addParameter(p, 'NumOrbits', 1);
    parse(p, varargin{:});
    o = p.Results;

    % --- Constants (WGS-84 / EGM-96) ---------------------------------------
    mu  = 3.986004418e14;   % m^3/s^2, Earth gravitational parameter
    Re  = 6378137;          % m, Earth equatorial radius
    wE  = 7.2921159e-5;     % rad/s, Earth rotation rate

    % --- Orbit size and period ---------------------------------------------
    rp = Re + o.Alt;                 % perigee radius, m
    a  = rp / (1 - o.Ecc);           % semi-major axis, m
    n  = sqrt(mu / a^3);             % mean motion, rad/s
    T  = 2*pi / n;                   % orbital period, s
    fprintf('Orbit: a = %.1f km, period = %.1f min, speed at perigee = %.3f km/s\n', ...
            a/1e3, T/60, sqrt(mu*(2/rp - 1/a))/1e3);

    % --- Simulated time and attitude ----------------------------------------
    [tq, q] = sig(out.logsout, 'q_true');
    tSim = tq(end);

    % Full orbit(s) for context, and the simulated span at the log rate
    tAll = linspace(0, o.NumOrbits * T, 2000).';
    [rAll, ~]   = kepler(tAll, a, o, n, mu);
    [rSim, vSim] = kepler(tq,   a, o, n, mu);

    % --- Figure 1: 3D view in ECI --------------------------------------------
    figure('Name', 'Orbit (ECI)');
    [ex, ey, ez] = sphere(48);
    surf(ex*Re/1e3, ey*Re/1e3, ez*Re/1e3, 'FaceColor', [0.55 0.7 0.95], ...
         'EdgeColor', [0.4 0.5 0.8], 'EdgeAlpha', 0.3, 'FaceAlpha', 0.6);
    hold on; axis equal; grid on; view(45, 25);
    plot3(rAll(:,1)/1e3, rAll(:,2)/1e3, rAll(:,3)/1e3, 'k-', 'LineWidth', 0.5);
    hSim = plot3(rSim(:,1)/1e3, rSim(:,2)/1e3, rSim(:,3)/1e3, 'r-', 'LineWidth', 3);
    plot3(rSim(1,1)/1e3, rSim(1,2)/1e3, rSim(1,3)/1e3, 'go', 'MarkerFaceColor', 'g');

    % Star tracker boresight (+z_B in ECI) every ~30 s along the simulated arc
    L = 0.25 * Re / 1e3;                                    % arrow length, km
    idx = unique(round(linspace(1, numel(tq), max(2, round(tSim/30)))));
    zI = zeros(numel(idx), 3);
    for j = 1:numel(idx)
        R = q2dcm(q(idx(j),:));
        zI(j,:) = R(:,3).';
    end
    hZ = quiver3(rSim(idx,1)/1e3, rSim(idx,2)/1e3, rSim(idx,3)/1e3, ...
                 L*zI(:,1), L*zI(:,2), L*zI(:,3), 0, 'm', 'LineWidth', 1.2);

    s = 1.5 * a / 1e3;                                      % ECI axes, km
    quiver3(0,0,0, s,0,0, 0, 'k'); text(s*1.05,0,0,'X_I');
    quiver3(0,0,0, 0,s,0, 0, 'k'); text(0,s*1.05,0,'Y_I');
    quiver3(0,0,0, 0,0,s, 0, 'k'); text(0,0,s*1.05,'Z_I (North)');
    xlabel('X_I (km)'); ylabel('Y_I (km)'); zlabel('Z_I (km)');
    legend([hSim hZ], {sprintf('simulated %g s', tSim), 'star tracker +z_B'}, ...
           'Location', 'northeastoutside');
    title(sprintf('Orbit in ECI: %g km, i = %g deg, period %.1f min', ...
                  o.Alt/1e3, o.Inc, T/60));

    % --- Figure 2: ground track ---------------------------------------------
    [latAll, lonAll] = groundTrack(tAll, rAll, wE);
    [latSim, lonSim] = groundTrack(tq,   rSim, wE);
    figure('Name', 'Ground track');
    hold on; grid on; box on;
    try                                     % coastlines if available
        c = load('coastlines', 'coastlat', 'coastlon');
        plot(c.coastlon, c.coastlat, 'Color', [0.6 0.6 0.6]);
    catch
    end
    plot(wrapLine(lonAll), wrapLine(latAll, lonAll), 'k.', 'MarkerSize', 3);
    plot(lonSim, latSim, 'r.', 'MarkerSize', 8);
    plot(lonSim(1), latSim(1), 'go', 'MarkerFaceColor', 'g');
    axis([-180 180 -90 90]); xlabel('Longitude (deg)'); ylabel('Latitude (deg)');
    title('Ground track (red = simulated span, green = start)');

    if nargout > 0
        orb = struct('t', tq, 'r', rSim, 'v', vSim, 'lat', latSim, ...
                     'lon', lonSim, 'a', a, 'T', T);
    end
end

% -------------------------------------------------------------------------
function [r, v] = kepler(t, a, o, n, mu)
%   ECI position and velocity (m, m/s) of a two-body orbit at times t.
    e  = o.Ecc;
    i  = deg2rad(o.Inc);  W = deg2rad(o.RAAN);  w = deg2rad(o.ArgP);
    nu0 = deg2rad(o.TA0);
    E0 = 2*atan(sqrt((1-e)/(1+e)) * tan(nu0/2));   % eccentric anomaly at t=0
    M  = (E0 - e*sin(E0)) + n*t(:);                % mean anomaly
    E  = M;                                        % Newton on Kepler's eq.
    for k = 1:20
        E = E - (E - e*sin(E) - M) ./ (1 - e*cos(E));
    end
    nu = 2*atan2(sqrt(1+e)*sin(E/2), sqrt(1-e)*cos(E/2));
    p  = a*(1 - e^2);
    rr = p ./ (1 + e*cos(nu));
    rPQW = [rr.*cos(nu), rr.*sin(nu), zeros(size(nu))];          % perifocal
    vPQW = sqrt(mu/p) * [-sin(nu), e + cos(nu), zeros(size(nu))];
    Q = Rz3(W) * Rx1(i) * Rz3(w);                % perifocal -> ECI
    r = rPQW * Q.';
    v = vPQW * Q.';
end

function [lat, lon] = groundTrack(t, r, wE)
%   Geocentric latitude and longitude (deg), Greenwich on X_I at t = 0.
    lat = rad2deg(asin(r(:,3) ./ vecnorm(r, 2, 2)));
    lon = rad2deg(atan2(r(:,2), r(:,1)) - wE*t(:));
    lon = mod(lon + 180, 360) - 180;
end

function y = wrapLine(x, lon)
%   Insert NaN where longitude jumps by 180 deg or more, to avoid lines
%   across the map. wrapLine(lon) or wrapLine(lat, lon).
    if nargin < 2, lon = x; end
    y = x;
    y([false; abs(diff(lon)) > 180]) = NaN;
end

function R = Rz3(a)
    R = [cos(a) -sin(a) 0; sin(a) cos(a) 0; 0 0 1];
end

function R = Rx1(a)
    R = [1 0 0; 0 cos(a) -sin(a); 0 sin(a) cos(a)];
end

function R = q2dcm(q)
%   Rotation matrix body -> inertial for a scalar-first unit quaternion.
    q = q(:) / norm(q);
    s = q(1); x = q(2); y = q(3); z = q(4);
    R = [1-2*(y^2+z^2), 2*(x*y - s*z), 2*(x*z + s*y);
         2*(x*y + s*z), 1-2*(x^2+z^2), 2*(y*z - s*x);
         2*(x*z - s*y), 2*(y*z + s*x), 1-2*(x^2+y^2)];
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
