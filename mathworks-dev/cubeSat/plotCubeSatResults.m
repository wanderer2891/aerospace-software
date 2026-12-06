function plotCubeSatResults(out)
%PLOTCUBESATRESULTS Plots for a cubesat_adcs run.
%   out = sim('cubesat_adcs');  plotCubeSatResults(out);
%
%   Figure 1  pointing error (true attitude vs guidance reference)
%   Figure 2  MEKF attitude error per axis with its 3-sigma bound
%   Figure 3  gyro bias, true vs estimated
%   Figure 4  wheel torque command and wheel momentum

    ls = out.logsout;
    [tE, qEst]  = sig(ls, 'q_est');
    [tT, qTrue] = sig(ls, 'q_true');
    [tR, qRef]  = sig(ls, 'q_ref');
    [~,  sigA]  = sig(ls, 'sig_att');
    [tB, bTrue] = sig(ls, 'b_true');
    [tb, bEst]  = sig(ls, 'b_est');
    [tU, u]     = sig(ls, 'u_cmd');
    [tH, h]     = sig(ls, 'h_wheel');

    % True attitude at the flight software instants
    qT = interp1(tT, qTrue, tE);
    qT = qT ./ vecnorm(qT, 2, 2);
    qR = interp1(tR, qRef, tE, 'previous');

    n = numel(tE);
    estErr = zeros(n, 3);   % body-frame rotation estimate -> truth, rad
    ptgErr = zeros(n, 1);   % rotation angle reference -> truth, rad
    for k = 1:n
        dq = qmult(qconj(qEst(k,:)), qT(k,:));
        estErr(k,:) = 2 * sign(dq(1)) * dq(2:4).';
        dp = qmult(qconj(qR(k,:)), qT(k,:));
        ptgErr(k) = 2 * acos(min(abs(dp(1)), 1));
    end

    as = 180 * 3600 / pi;   % rad -> arcsec
    lbl = {'x', 'y', 'z'};

    figure('Name', 'Pointing error');
    semilogy(tE, rad2deg(ptgErr)); grid on;
    xlabel('Time (s)'); ylabel('Error (deg)');
    title('Pointing error, true attitude vs reference');

    figure('Name', 'MEKF attitude error');
    for i = 1:3
        subplot(3, 1, i);
        plot(tE, estErr(:,i) * as, tE, 3*sigA(:,i) * as, 'r--', tE, -3*sigA(:,i) * as, 'r--');
        grid on; ylabel([lbl{i} ' (arcsec)']);
        ylim(max(10*sigA(end,i)*as, 1) * [-1 1]);
        if i == 1, title('MEKF attitude error and 3\sigma bound'); end
    end
    xlabel('Time (s)');

    figure('Name', 'Gyro bias');
    for i = 1:3
        subplot(3, 1, i);
        plot(tB, rad2deg(bTrue(:,i)), tb, rad2deg(bEst(:,i)), '--');
        grid on; ylabel([lbl{i} ' (deg/s)']);
        if i == 1, title('Gyro bias'); legend('true', 'estimated'); end
    end
    xlabel('Time (s)');

    figure('Name', 'Wheels');
    subplot(2, 1, 1); plot(tU, u * 1e3); grid on;
    ylabel('Torque (mN m)'); title('Wheel torque command'); legend(lbl);
    subplot(2, 1, 2); plot(tH, h * 1e3); grid on;
    ylabel('Momentum (mN m s)'); xlabel('Time (s)'); legend(lbl);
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
