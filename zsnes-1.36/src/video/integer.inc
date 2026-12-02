; Shared names and geometry for the SDL and DirectDraw integer presets.
%macro IntegerModes 1
    %1 '3X INTEGER WIN',768,672,3,0
    %1 '4X INTEGER WIN',1024,896,4,0
    %1 '5X INTEGER WIN',1280,1120,5,0
    %1 '6X INTEGER WIN',1536,1344,6,0
    %1 '7X INTEGER WIN',1792,1568,7,0
    %1 '8X INTEGER WIN',2048,1792,8,0
    %1 '9X INTEGER WIN',2304,2016,9,0
    %1 '1280x720 I WIN',1280,720,0,0
    %1 '1920x1080 I WIN',1920,1080,0,0
    %1 '2560x1440 I WIN',2560,1440,0,0
    %1 '3840x2160 I WIN',3840,2160,0,0
    %1 'DESKTOP INT FULL',0,0,0,1
%endmacro
%macro ModeName 5
%%start: db %1
    times 17-($-%%start) db ' '
    db 0
%endmacro
%macro ModeGeometry 5
    dw %2,%3,%4,%5
%endmacro
