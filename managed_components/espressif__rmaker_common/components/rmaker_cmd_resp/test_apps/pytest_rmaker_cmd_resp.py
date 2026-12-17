# SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
# SPDX-License-Identifier: Apache-2.0

from pytest_embedded_idf.dut import IdfDut
from pytest_embedded_idf.utils import idf_parametrize

TARGETS = ['esp32', 'esp32s2', 'esp32s3', 'esp32c2', 'esp32c3', 'esp32c5', 'esp32c6', 'esp32h2',
           'esp32p4', 'linux']


@idf_parametrize('target', TARGETS, indirect=['target'])
def test_cmd_resp(dut: IdfDut):
    """Test command parsing and response building, including malformed TLV input"""
    dut.expect("Press ENTER to see the list of tests")
    dut.write('')
    dut.expect("Enter test for running")
    dut.write('[cmd_resp]')
    res = dut.expect(r"(\d+) Tests (\d+) Failures \d+ Ignored")
    assert int(res.group(1)) > 0, "no tests ran in [cmd_resp]"
    assert int(res.group(2)) == 0, f"{res.group(2).decode()} failures in [cmd_resp]"
