# project.tcl — TermOS GPU Quartus projesini sifirdan kurar.
#
# Kullanim (fpga/quartus klasorunden):
#   quartus_sh -t project.tcl
#   quartus_sh --flow compile termos_gpu
# ya da fpga klasorunden:  make build
#
# .qpf/.qsf dosyalari bu scriptten uretilir ve repoya girmez; kaynak bu
# dosya ile pins.tcl'dir. Yeni bir RTL dosyasi eklenince asagidaki listeye yaz.

set project_name termos_gpu

# Kaynak dosyalar (fpga/quartus'a gore goreli)
set rtl_files {
    ../rtl/top.v
    ../rtl/vga_timing.v
}

project_new -overwrite -family "Cyclone IV E" -part EP4CE10E22C8 $project_name

set_global_assignment -name TOP_LEVEL_ENTITY top
set_global_assignment -name VERILOG_INPUT_VERSION VERILOG_2001
set_global_assignment -name PROJECT_OUTPUT_DIRECTORY output_files
set_global_assignment -name NUM_PARALLEL_PROCESSORS ALL

foreach f $rtl_files {
    set_global_assignment -name VERILOG_FILE $f
}
set_global_assignment -name SDC_FILE termos_gpu.sdc

# Pin atamalari (PIN_TODO kalmissa burada hata verir ve proje kurulmaz)
source pins.tcl

export_assignments
project_close
post_message "project.tcl: $project_name projesi kuruldu."
