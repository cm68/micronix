-- rom4k_sel.vhd - 4 KB level 1 boot selector, altsyncram with a MIF.
--
-- mon5.0's level 0 monitor copies this image out of the selector's
-- socket at physical 0xFF0000 and runs it at 0x0F000.  On this board
-- there is no socket: the image is a block ROM and ext_sel decodes
-- the 0xFF bank locally, so no S-100 cycle is made there.
--
-- The image is l1boot.mif, generated from l1boot.bin by
-- hw/fpga-sbc/tools/bin2mif.py.  The write port is tied off in
-- v11_top; this is a ROM.

library ieee;
use ieee.std_logic_1164.all;

library altera_mf;
use altera_mf.all;

entity rom4k_sel is
	port(
		address		: in  std_logic_vector(11 downto 0);
		clock		: in  std_logic;
		q			: out std_logic_vector(7 downto 0));
end rom4k_sel;

architecture syn of rom4k_sel is

	signal sub_wire0 : std_logic_vector(7 downto 0);

	component altsyncram
	generic(
		clock_enable_input_a		: string;
		clock_enable_output_a		: string;
		init_file					: string;
		init_file_layout			: string;
		intended_device_family		: string;
		lpm_hint					: string;
		lpm_type					: string;
		numwords_a					: natural;
		operation_mode				: string;
		outdata_aclr_a				: string;
		outdata_reg_a				: string;
		power_up_uninitialized		: string;
		widthad_a					: natural;
		width_a						: natural;
		width_byteena_a				: natural);
	port(
		address_a	: in  std_logic_vector(11 downto 0);
		clock0		: in  std_logic;
		data_a		: in  std_logic_vector(7 downto 0);
		wren_a		: in  std_logic;
		q_a			: out std_logic_vector(7 downto 0));
	end component;

begin

	q <= sub_wire0;

	altsyncram_component : altsyncram
	generic map(
		clock_enable_input_a	=> "BYPASS",
		clock_enable_output_a	=> "BYPASS",
		init_file				=> "l1boot.mif",
		init_file_layout		=> "PORT_A",
		intended_device_family	=> "Cyclone IV E",
		lpm_hint				=> "ENABLE_RUNTIME_MOD=NO",
		lpm_type				=> "altsyncram",
		numwords_a				=> 4096,
		operation_mode			=> "SINGLE_PORT",
		outdata_aclr_a			=> "NONE",
		outdata_reg_a			=> "UNREGISTERED",
		power_up_uninitialized	=> "FALSE",
		widthad_a				=> 12,
		width_a					=> 8,
		width_byteena_a			=> 1)
	port map(
		address_a	=> address,
		clock0		=> clock,
		data_a		=> (others => '0'),
		wren_a		=> '0',
		q_a			=> sub_wire0);

end syn;
