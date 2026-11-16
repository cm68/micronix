-- dpram1k.vhd - the HDCA's 1 KB buffer, two independent clocks.
--
-- Port A is the CPU side: the HDCA's sector page (address 0-511) and
-- header page (512-515), byte at a time through the data port.
-- Port B is the SD block engine at 50 MHz, one 512-byte sector at a
-- time.  Independent clocks, so altsyncram in DUAL_PORT mode.
--
-- 1 KB = 512-byte sector page + 512-byte header page, exactly the
-- controller's buffer[1024].

library ieee;
use ieee.std_logic_1164.all;

library altera_mf;
use altera_mf.all;

entity dpram1k is
	port(
		clk_a		: in  std_logic;
		addr_a		: in  std_logic_vector(9 downto 0);
		din_a		: in  std_logic_vector(7 downto 0);
		we_a		: in  std_logic;
		dout_a		: out std_logic_vector(7 downto 0);

		clk_b		: in  std_logic;
		addr_b		: in  std_logic_vector(9 downto 0);
		din_b		: in  std_logic_vector(7 downto 0);
		we_b		: in  std_logic;
		dout_b		: out std_logic_vector(7 downto 0));
end dpram1k;

architecture syn of dpram1k is

	signal q_a, q_b : std_logic_vector(7 downto 0);

	component altsyncram
	generic(
		clock_enable_input_a		: string;
		clock_enable_input_b		: string;
		clock_enable_output_a		: string;
		clock_enable_output_b		: string;
		intended_device_family		: string;
		lpm_hint					: string;
		lpm_type					: string;
		numwords_a					: natural;
		numwords_b					: natural;
		operation_mode				: string;
		outdata_aclr_a				: string;
		outdata_aclr_b				: string;
		outdata_reg_a				: string;
		outdata_reg_b				: string;
		power_up_uninitialized		: string;
		widthad_a					: natural;
		widthad_b					: natural;
		width_a						: natural;
		width_b						: natural;
		width_byteena_a				: natural;
		width_byteena_b				: natural);
	port(
		address_a	: in  std_logic_vector(9 downto 0);
		address_b	: in  std_logic_vector(9 downto 0);
		clock0		: in  std_logic;
		clock1		: in  std_logic;
		data_a		: in  std_logic_vector(7 downto 0);
		data_b		: in  std_logic_vector(7 downto 0);
		wren_a		: in  std_logic;
		wren_b		: in  std_logic;
		q_a			: out std_logic_vector(7 downto 0);
		q_b			: out std_logic_vector(7 downto 0));
	end component;

begin

	dout_a <= q_a;
	dout_b <= q_b;

	altsyncram_component : altsyncram
	generic map(
		clock_enable_input_a	=> "BYPASS",
		clock_enable_input_b	=> "BYPASS",
		clock_enable_output_a	=> "BYPASS",
		clock_enable_output_b	=> "BYPASS",
		intended_device_family	=> "Cyclone IV E",
		lpm_hint				=> "ENABLE_RUNTIME_MOD=NO",
		lpm_type				=> "altsyncram",
		numwords_a				=> 1024,
		numwords_b				=> 1024,
		operation_mode			=> "BIDIR_DUAL_PORT",
		outdata_aclr_a			=> "NONE",
		outdata_aclr_b			=> "NONE",
		outdata_reg_a			=> "UNREGISTERED",
		outdata_reg_b			=> "UNREGISTERED",
		power_up_uninitialized	=> "FALSE",
		widthad_a				=> 10,
		widthad_b				=> 10,
		width_a					=> 8,
		width_b					=> 8,
		width_byteena_a			=> 1,
		width_byteena_b			=> 1)
	port map(
		address_a	=> addr_a,
		address_b	=> addr_b,
		clock0		=> clk_a,
		clock1		=> clk_b,
		data_a		=> din_a,
		data_b		=> din_b,
		wren_a		=> we_a,
		wren_b		=> we_b,
		q_a			=> q_a,
		q_b			=> q_b);

end syn;
