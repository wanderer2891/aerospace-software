function qc = qconj(q)
%QCONJ Quaternion conjugate, scalar first.
%#codegen
    q  = q(:);
    qc = [q(1); -q(2:4)];
end
