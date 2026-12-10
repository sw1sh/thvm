module \live_check
  wire width 1 input 1 \A
  wire width 1 input 2 \EN
  cell $live $l
    connect \A \A
    connect \EN \EN
  end
end
