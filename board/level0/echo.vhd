-- ALBATROSS Level 0 only. One outstanding read, one outstanding write.
-- The world holds all 13 input bits until it observes the echoed GPIO word.
-- SW7 alternates, so an unchanged input blocks the next read at ARREADY.
library ieee;
use ieee.std_logic_1164.all;

entity lab_axil is
  port (
    clk, reset_n : in std_logic;
    awvalid : in std_logic; awready : out std_logic; awaddr : in std_logic_vector(31 downto 0);
    wvalid : in std_logic; wready : out std_logic; wdata : in std_logic_vector(31 downto 0);
    wstrb : in std_logic_vector(3 downto 0);
    bvalid : out std_logic; bready : in std_logic; bresp : out std_logic_vector(1 downto 0);
    arvalid : in std_logic; arready : out std_logic; araddr : in std_logic_vector(31 downto 0);
    rvalid : out std_logic; rready : in std_logic; rdata : out std_logic_vector(31 downto 0);
    rresp : out std_logic_vector(1 downto 0);
    switches : in std_logic_vector(7 downto 0); buttons : in std_logic_vector(4 downto 0);
    gpio_observed, count_observed, ticks_observed : out std_logic_vector(31 downto 0);
    irq : out std_logic
  );
end entity;

architecture loopback of lab_axil is
  signal last_tag, rv, bv, have_address, have_data : std_logic;
  signal address, data : std_logic_vector(31 downto 0);
  signal mask : std_logic_vector(3 downto 0);
begin
  count_observed <= (others => '0');
  ticks_observed <= (others => '0');
  irq <= '0';
  arready <= (switches(7) xor last_tag) and not rv;
  rvalid <= rv;
  awready <= not have_address and not bv;
  wready <= not have_data and not bv;
  bvalid <= bv;
  process(clk, reset_n)
  begin
    if reset_n = '0' then
      last_tag <= '0'; rv <= '0'; bv <= '0';
      have_address <= '0'; have_data <= '0';
      address <= (others => '0'); data <= (others => '0'); mask <= (others => '0');
      rresp <= "00"; bresp <= "00"; rdata <= (others => '0');
      gpio_observed <= (others => '0');
    elsif rising_edge(clk) then
      if rv = '1' and rready = '1' then rv <= '0'; end if;
      if bv = '1' and bready = '1' then bv <= '0'; end if;
      if arvalid = '1' and arready = '1' then
        last_tag <= switches(7);
        rv <= '1';
        rresp <= "11";
        if araddr = x"00000028" then
          rdata <= x"0000" & "000" & buttons & switches;
          rresp <= "00";
        end if;
      end if;
      if awvalid = '1' and awready = '1' then
        have_address <= '1'; address <= awaddr;
      end if;
      if wvalid = '1' and wready = '1' then
        have_data <= '1'; data <= wdata; mask <= wstrb;
      end if;
      if have_address = '1' and have_data = '1' then
        have_address <= '0'; have_data <= '0'; bv <= '1';
        bresp <= "11";
        if address = x"00000008" and mask = "1111" then
          gpio_observed <= data;
          bresp <= "00";
        end if;
      end if;
    end if;
  end process;
end architecture;
